import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import test from "node:test";
import { mockCatalog } from "../src/dev/fixtures.ts";
import {
  buildUpdateAllActions,
  classifyVersionAction,
  compareVersions,
  computePresetSelection,
  computeUpdatesAvailable,
  describeDetectedLayout,
  ensureHomebrewRequirement,
  filterExtensions,
  getBundleVersions,
  getCatalogPackagesForSource,
  getExtensionStatus,
  getExtensionVersions,
  importSelectionFromScan,
  isApiCompatible,
  normalizeRepoInput,
  searchStorePackages,
} from "../src/lib/storeLogic.ts";

const catalogPath = path.resolve(import.meta.dirname, "../../ipod-things/catalog.json");
const realCatalog = fs.existsSync(catalogPath)
  ? JSON.parse(fs.readFileSync(catalogPath, "utf8"))
  : mockCatalog;

test("compareVersions orders semver and short versions", () => {
  assert.equal(compareVersions("0.1.0", "1.0.0"), -1);
  assert.equal(compareVersions("1.0", "1.0.0"), 0);
  assert.equal(compareVersions("1.3.0", "0.2.0"), 1);
});

test("computeUpdatesAvailable detects outdated extension versions and hash changes", () => {
  const scan = {
    root: "/media/IPOD",
    layout: "revola_backbone",
    has_revola_bin: true,
    revola_bin_sha256: null,
    has_loader_bin: true,
    has_reprise_osos: false,
    has_reprise_loader: false,
    has_root_revola_bin: false,
    has_root_loader_bin: false,
    reprise_osos_matches_revola: false,
    migration_recommended: false,
    has_ipod_control: true,
    extensions: [
      {
        id: "lyrics",
        name: "Lyrics",
        version: "0.1.0",
        author: "0xAu",
        extension_type: "media",
        stability: "beta",
        file_name: "lyrics.rvx",
        bytes: 100,
        sha256: "old",
      },
      {
        id: "hold-standby-clock",
        name: "Hold Standby Clock",
        version: realCatalog.extensions.find((e) => e.id === "hold-standby-clock").version,
        author: "0xAu",
        extension_type: "customization",
        stability: "beta",
        file_name: "hold-standby-clock.rvx",
        bytes: realCatalog.extensions.find((e) => e.id === "hold-standby-clock").bytes,
        sha256: realCatalog.extensions.find((e) => e.id === "hold-standby-clock").sha256,
      },
    ],
    games: [
      { id: "doodlejump", folder: "doodlejump", kind: "game", name: "Doodle Jump", version: "0.2.0", total_bytes: 100 },
    ],
    reprise_games: [],
    apple_games_count: 0,
    apps: [],
  };

  const expectedLyricsVersion = realCatalog.extensions.find((e) => e.id === "lyrics").version;
  const expectedDoodleVersion = realCatalog.games.find((g) => g.id === "doodlejump").version;
  const updates = computeUpdatesAvailable(realCatalog, scan);
  assert.deepEqual(
    updates.map((u) => [u.id, u.installedVersion, u.latestVersion]),
    [
      ["lyrics", "0.1.0", expectedLyricsVersion],
      ["doodlejump", "0.2.0", expectedDoodleVersion],
    ],
  );
  assert.deepEqual(buildUpdateAllActions(realCatalog, scan), [
    { action: "update_extension", id: "lyrics" },
    { action: "update_game", id: "doodlejump" },
  ]);

  const hscItem = realCatalog.extensions.find((e) => e.id === "hold-standby-clock");
  assert.equal(getExtensionStatus(hscItem, scan).status, "up_to_date");
});

test("computePresetSelection and ensureHomebrewRequirement handle games/apps", () => {
  const minimal = computePresetSelection(realCatalog, "minimal");
  assert.deepEqual(minimal, { extensions: [], games: [], apps: [] });

  const withGame = ensureHomebrewRequirement({
    extensions: ["hold-standby-clock"],
    games: ["doodlejump"],
    apps: [],
  });
  assert.equal(withGame.autoAddedHomebrew, true);
  assert.ok(withGame.selection.extensions.includes("homebrew"));

  const everything = computePresetSelection(realCatalog, "everything");
  assert.equal(everything.extensions.length, realCatalog.extensions.length);
  assert.equal(everything.games.length, realCatalog.games.length);
  assert.equal(everything.apps.length, realCatalog.apps.length);
});

test("filterExtensions filters by type and query", () => {
  const custom = filterExtensions(realCatalog.extensions, "customization", "");
  assert.ok(custom.every((e) => e.type === "customization"));
  assert.ok(custom.some((e) => e.id === "hold-standby-clock"));
  const searched = filterExtensions(realCatalog.extensions, "all", "0xAu");
  assert.ok(searched.some((e) => e.id === "silent-remote-volume"));
});

test("importSelectionFromScan and describeDetectedLayout import RepriseOS and RevolaOS content", () => {
  assert.match(describeDetectedLayout("reprise_os").title, /RepriseOS/);
  assert.match(describeDetectedLayout("revola_root_legacy").title, /Legacy root RevolaOS/);
  assert.match(
    describeDetectedLayout("reprise_bootloader_with_revision_os").title,
    /RepriseOS bootloader/,
  );

  const scan = {
    root: "/media/IPOD",
    layout: "reprise_os",
    has_revola_bin: false,
    revola_bin_sha256: null,
    has_loader_bin: false,
    has_reprise_osos: true,
    has_reprise_loader: true,
    has_root_revola_bin: false,
    has_root_loader_bin: false,
    reprise_osos_matches_revola: false,
    migration_recommended: true,
    has_ipod_control: true,
    extensions: [{ id: "iap2" }],
    games: [],
    reprise_games: [{ id: "2048" }],
    apple_games_count: 49,
    apps: [],
  };
  const imported = importSelectionFromScan(realCatalog, scan);
  assert.deepEqual(imported.games, ["2048"]);
  assert.ok(imported.extensions.includes("iap2"));
  assert.ok(imported.extensions.includes("homebrew"));
});

test("normalizeRepoInput and isApiCompatible validate custom Git repositories", () => {
  assert.equal(
    normalizeRepoInput("alice/ipod-mods"),
    "https://raw.githubusercontent.com/alice/ipod-mods/main/catalog.json",
  );
  assert.equal(
    normalizeRepoInput("alice/ipod-mods@beta"),
    "https://raw.githubusercontent.com/alice/ipod-mods/beta/catalog.json",
  );
  assert.equal(
    normalizeRepoInput("https://github.com/alice/ipod-mods"),
    "https://raw.githubusercontent.com/alice/ipod-mods/main/catalog.json",
  );
  assert.equal(
    normalizeRepoInput("https://github.com/alice/ipod-mods.git"),
    "https://raw.githubusercontent.com/alice/ipod-mods/main/catalog.json",
  );
  assert.equal(
    normalizeRepoInput("https://github.com/alice/ipod-mods/tree/beta"),
    "https://raw.githubusercontent.com/alice/ipod-mods/beta/catalog.json",
  );
  assert.equal(
    normalizeRepoInput("https://example.com/custom/catalog.json"),
    "https://example.com/custom/catalog.json",
  );
  assert.throws(() => normalizeRepoInput("http://example.com/catalog.json"));
  assert.throws(() => normalizeRepoInput("not-a-repo"));

  assert.equal(isApiCompatible("1.74", "1.74"), true);
  assert.equal(isApiCompatible("1.70", "1.74"), true);
  assert.equal(isApiCompatible("1.80", "1.74"), false);
  assert.equal(isApiCompatible("2.0", "1.74"), false);
});

test("version history helpers and cross-repo package search work on catalog data", () => {
  assert.equal(classifyVersionAction(null, null, "1.0.0", "sha-1"), "install");
  assert.equal(classifyVersionAction("1.0.0", "sha-1", "1.1.0", "sha-2"), "update");
  assert.equal(classifyVersionAction("1.1.0", "sha-2", "1.0.0", "sha-1"), "downgrade");
  assert.equal(classifyVersionAction("1.0.0", "sha-1", "1.0.0", "sha-1"), "installed");
  assert.equal(classifyVersionAction("1.0.0", "old-sha", "1.0.0", "new-sha"), "reinstall");

  for (const catalog of fs.existsSync(catalogPath) ? [mockCatalog, realCatalog] : [mockCatalog]) {
    const minVersions = catalog === mockCatalog ? 2 : 1;
    for (const id of ["appearance", "hold-standby-clock", "iap2", "lyrics"]) {
      const ext = catalog.extensions.find((e) => e.id === id);
      assert.ok(ext, `expected ${id} in catalog`);
      const versions = getExtensionVersions(ext);
      assert.ok(versions.length >= minVersions, `${id} should list at least ${minVersions} version(s)`);
      assert.equal(versions[0].version, ext.version);
    }
    const doodle = catalog.games.find((g) => g.id === "doodlejump");
    assert.ok(doodle);
    const doodleVersions = getBundleVersions(doodle);
    assert.ok(doodleVersions.length >= minVersions);
    assert.equal(doodleVersions[0].version, doodle.version);

    const searchHits = searchStorePackages(catalog, "doodle");
    assert.ok(searchHits.some((hit) => hit.kind === "game" && hit.item.id === "doodlejump"));
    const repoHits = searchStorePackages(catalog, "", catalog.repo);
    assert.equal(
      repoHits.length,
      catalog.extensions.length + catalog.games.length + catalog.apps.length,
    );
  }
});

test("getCatalogPackagesForSource and searchStorePackages include custom source overrides", () => {
  const customUrl = "https://raw.githubusercontent.com/aurelian-th/goldrush/main/catalog.json";
  const officialExt = mockCatalog.extensions[0];
  const forkedExt = {
    ...officialExt,
    author: "0xAu (goldRush)",
    source_repo: "aurelian-th/goldrush",
    source_url: customUrl,
  };
  const customOnlyGame = {
    ...mockCatalog.games[0],
    id: "goldrush-exclusives",
    name: "GoldRush Exclusive",
    source_repo: "aurelian-th/goldrush",
    source_url: customUrl,
  };
  const catalog = {
    ...mockCatalog,
    sources: [
      ...(mockCatalog.sources ?? []),
      {
        repo: "aurelian-th/goldrush",
        name: "goldRush",
        url: customUrl,
        official: false,
        ok: true,
        added_extensions: 0,
        added_games: 1,
        added_apps: 0,
        total_extensions: 1,
        total_games: 1,
        total_apps: 0,
        skipped_duplicates: 1,
        skipped_incompatible: 0,
        extensions: [forkedExt],
        games: [customOnlyGame],
        apps: [],
      },
    ],
  };

  const scoped = getCatalogPackagesForSource(catalog, "aurelian-th/goldrush");
  assert.equal(scoped.extensions.length, 1);
  assert.equal(scoped.extensions[0].source_repo, "aurelian-th/goldrush");
  assert.equal(scoped.games.length, 1);
  assert.equal(scoped.games[0].id, "goldrush-exclusives");

  const searchHits = searchStorePackages(catalog, "appearance", "aurelian-th/goldrush");
  assert.equal(searchHits.length, 1);
  assert.equal(searchHits[0].item.source_url, customUrl);
});

