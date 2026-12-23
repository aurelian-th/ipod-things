import assert from "node:assert/strict";
import test from "node:test";
import {
  basenameOfPath,
  filterGames,
  installedGuidSet,
  isGameSelectable,
  mergeGameScreenshots,
  mergeSourcePaths,
  reconcileSelectedGuids,
  selectableGameGuids,
  summarizeSelection,
} from "../src/lib/games.ts";

const sampleGame = (overrides = {}) => ({
  guid: "11111111-1111-1111-1111-111111111111",
  name: "Vortex",
  version: "1.0",
  bytes: 12_000_000,
  cover: null,
  screenshots: [],
  blocked: null,
  ...overrides,
});

test("mergeSourcePaths deduplicates, trims, and preserves order", () => {
  const merged = mergeSourcePaths(
    ["/games/vortex.ipg", "  "],
    ["/games/vortex.ipg", " /games/olsro ", "/games/klondike.ipg"],
  );
  assert.deepEqual(merged, ["/games/vortex.ipg", "/games/olsro", "/games/klondike.ipg"]);
});

test("mergeGameScreenshots merges primary and bundled screenshots without duplicates", () => {
  const merged = mergeGameScreenshots(
    ["data:image/png;base64,AAA", "data:image/png;base64,BBB"],
    ["data:image/png;base64,BBB", "data:image/png;base64,CCC", ""],
  );
  assert.deepEqual(merged, [
    "data:image/png;base64,AAA",
    "data:image/png;base64,BBB",
    "data:image/png;base64,CCC",
  ]);
  assert.deepEqual(mergeGameScreenshots(null, undefined), []);
});

test("filterGames matches name, guid, and version case-insensitively", () => {
  const games = [
    sampleGame({ guid: "GUID-VORTEX", name: "Vortex", version: "1.2" }),
    sampleGame({ guid: "GUID-PEGGLE", name: "Peggle", version: "2.0" }),
  ];
  assert.equal(filterGames(games, "").length, 2);
  assert.deepEqual(
    filterGames(games, "peg").map((g) => g.name),
    ["Peggle"],
  );
  assert.deepEqual(
    filterGames(games, "guid-vortex").map((g) => g.name),
    ["Vortex"],
  );
  assert.deepEqual(
    filterGames(games, "2.0").map((g) => g.name),
    ["Peggle"],
  );
});

test("selectableGameGuids excludes blocked and already installed games", () => {
  const installed = [sampleGame({ guid: "G-INST", name: "Installed Game" })];
  const available = [
    sampleGame({ guid: "G-INST", name: "Installed Game" }),
    sampleGame({ guid: "G-OK", name: "Compatible Game" }),
    sampleGame({ guid: "G-BLK", name: "Blocked Game", blocked: "Incompatible binary" }),
  ];
  const library = {
    installed,
    available,
    warnings: [],
    authorization_present: true,
    free_bytes: 50_000_000,
  };
  const installedSet = installedGuidSet(library);
  assert.equal(isGameSelectable(available[0], installedSet), false);
  assert.equal(isGameSelectable(available[1], installedSet), true);
  assert.equal(isGameSelectable(available[2], installedSet), false);
  assert.deepEqual(selectableGameGuids(library), ["G-OK"]);
});

test("reconcileSelectedGuids drops removed, installed, or blocked games", () => {
  const library = {
    installed: [sampleGame({ guid: "G-INST" })],
    available: [
      sampleGame({ guid: "G-OK-1" }),
      sampleGame({ guid: "G-OK-2" }),
      sampleGame({ guid: "G-BLK", blocked: "Unsupported" }),
    ],
    warnings: [],
    authorization_present: false,
    free_bytes: null,
  };
  const reconciled = reconcileSelectedGuids(
    new Set(["G-OK-1", "G-INST", "G-BLK", "G-GONE"]),
    library,
  );
  assert.deepEqual([...reconciled], ["G-OK-1"]);
});

test("summarizeSelection calculates total bytes, remaining space, and overflow", () => {
  const library = {
    installed: [],
    available: [
      sampleGame({ guid: "G1", name: "A", bytes: 10_000 }),
      sampleGame({ guid: "G2", name: "B", bytes: 25_000 }),
      sampleGame({ guid: "G3", name: "C", bytes: 5_000, blocked: "Blocked" }),
    ],
    warnings: [],
    authorization_present: true,
    free_bytes: 30_000,
  };
  const ok = summarizeSelection(library, new Set(["G1", "G3"]));
  assert.equal(ok.count, 1);
  assert.equal(ok.totalBytes, 10_000);
  assert.equal(ok.remainingBytes, 20_000);
  assert.equal(ok.exceedsFreeSpace, false);

  const over = summarizeSelection(library, new Set(["G1", "G2"]));
  assert.equal(over.count, 2);
  assert.equal(over.totalBytes, 35_000);
  assert.equal(over.remainingBytes, -5_000);
  assert.equal(over.exceedsFreeSpace, true);
});

test("basenameOfPath extracts leaf name across POSIX and Windows paths", () => {
  assert.equal(basenameOfPath("/home/user/Games/Vortex.ipg"), "Vortex.ipg");
  assert.equal(basenameOfPath("/home/user/Games/Olsro/"), "Olsro");
  assert.equal(basenameOfPath("C:\\Games\\Peggle.ipg"), "Peggle.ipg");
  assert.equal(basenameOfPath("simple"), "simple");
});

test("the Games preview rescans after a partial install and only offers missing games", async () => {
  const { createMockBackend } = await import("../src/dev/mockBackend.ts");
  const { findScenario } = await import("../src/dev/scenarios.ts");
  const backend = createMockBackend(findScenario("games"), async () => {});
  const root = "/media/IPOD";
  const paths = await backend.invoke("pick_game_sources", { folders: false });
  const scan = () => backend.invoke("scan_games", { root, paths });
  const before = await scan();
  const selected = selectableGameGuids(before);
  assert.equal(selected.length, 2);
  const onEvent = backend.createChannel();
  onEvent.onmessage = () => void backend.invoke("cancel_games");
  await assert.rejects(
    backend.invoke("install_games", { root, paths, selected, reviewId: before.review_id, onEvent }),
    /cancelled/,
  );
  const after = await scan();
  assert.equal(after.installed.length, before.installed.length + 1);
  assert.deepEqual([...reconcileSelectedGuids(new Set(selected), after)], selected.slice(1));
});

test("space review includes cluster rounding and the drive reserve", () => {
  const library = {
    available: [sampleGame({ guid: "G", bytes: 10, allocated_bytes: 32768 })],
    installed: [],
    free_bytes: 35000,
    space_margin: 4096,
  };
  const review = summarizeSelection(library, new Set(["G"]));
  assert.equal(review.totalBytes, 10);
  assert.equal(review.remainingBytes, 2232);
  assert.equal(review.exceedsFreeSpace, true);
});

test("catalog previews accept custom sources, isolate Apple games and exclude unsafe URLs", async () => {
  const { catalogPreviews } = await import("../src/lib/gameScreenshots.ts");
  const catalog = {
    games: [{ id: "demo", name: "Demo", screenshots: ["https://one.example/a.png"] }],
    sources: [
      {
        ok: true,
        games: [
          {
            id: "Demo",
            name: "Other",
            screenshots: [
              "https://one.example/a.png",
              "file:///tmp/example",
              "https://two.example/b.jpg",
            ],
          },
        ],
      },
    ],
    apple_game_previews: [
      { guid: "DEMO", name: "Apple", screenshots: ["https://two.example/c.jpg"] },
    ],
  };
  assert.deepEqual(catalogPreviews(catalog, "homebrew")[0].screenshots, [
    "https://one.example/a.png",
    "https://two.example/b.jpg",
  ]);
  assert.deepEqual(catalogPreviews(catalog, "apple")[0].screenshots, ["https://two.example/c.jpg"]);
  assert.deepEqual(catalogPreviews({ games: [] }, "apple"), []);
  assert.deepEqual(catalogPreviews(null, "homebrew"), []);
});
