import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import test from "node:test";
import { mockCatalog } from "../src/dev/fixtures.ts";
import {
  compareFirmwareVersions,
  isFirmwareUpdateAvailable,
} from "../src/lib/storeLogic.ts";
import {
  BUILTIN_THEME_PRESETS,
  cloneThemeSpec,
  contrastRatio,
  slugifyThemeId,
  specFromCatalogTheme,
} from "../src/lib/themeMaker.ts";

const catalogPath = path.resolve(import.meta.dirname, "../../ipod-things/catalog.json");
const realCatalog = fs.existsSync(catalogPath)
  ? JSON.parse(fs.readFileSync(catalogPath, "utf8"))
  : mockCatalog;

test("compareFirmwareVersions and isFirmwareUpdateAvailable handle semver and prefixes", () => {
  assert.equal(compareFirmwareVersions("1.79.0", "1.80.0"), -1);
  assert.equal(compareFirmwareVersions("v1.80.0", "1.80.0"), 0);
  assert.equal(compareFirmwareVersions("1.80.1", "1.80.0"), 1);
  assert.equal(compareFirmwareVersions("1.79.0-dev", "1.80.0"), -1);

  assert.equal(isFirmwareUpdateAvailable("1.79.0", "1.80.0"), true);
  assert.equal(isFirmwareUpdateAvailable("1.80.0", "1.80.0"), false);
  assert.equal(isFirmwareUpdateAvailable("1.81.0", "1.80.0"), false);
  assert.equal(isFirmwareUpdateAvailable(null, "1.80.0"), false);
  assert.equal(isFirmwareUpdateAvailable("0.0.0-dev", "1.80.0"), true);
});

test("slugifyThemeId produces safe lowercase filesystem slugs", () => {
  assert.equal(slugifyThemeId("Caesar Veridis"), "caesar-veridis");
  assert.equal(slugifyThemeId("  iOS 26 Glass!  "), "ios-26-glass");
  assert.equal(slugifyThemeId("___"), "custom-theme");
});

test("contrastRatio matches WCAG bounds and all built-in presets meet 4.5:1", () => {
  assert.ok(Math.abs(contrastRatio("#000000", "#ffffff") - 21) < 0.05);
  assert.ok(Math.abs(contrastRatio("#ffffff", "#ffffff") - 1) < 0.01);

  for (const preset of BUILTIN_THEME_PRESETS) {
    for (const mode of ["light", "dark"]) {
      const a = preset.spec[mode];
      assert.ok(
        contrastRatio(a.text, a.background) >= 4.5,
        `${preset.id} ${mode} text/background contrast < 4.5`,
      );
      assert.ok(
        contrastRatio(a.on_accent, a.accent_fill) >= 4.5,
        `${preset.id} ${mode} on_accent/accent_fill contrast < 4.5`,
      );
      assert.ok(
        contrastRatio(a.accent_text, a.background) >= 4.5,
        `${preset.id} ${mode} accent_text/background contrast < 4.5`,
      );
    }
  }
});

test("cloneThemeSpec deep clones nested objects and icon swaps", () => {
  const original = BUILTIN_THEME_PRESETS[0].spec;
  const copy = cloneThemeSpec(original);
  copy.light.accent_fill = "#123456";
  copy.light.icon_swaps.push({
    owner: "revola",
    asset: "general",
    image_base64: "iVBORw0KGgo=",
    auto_reflect: true,
  });
  assert.notEqual(original.light.accent_fill, "#123456");
  assert.equal(original.light.icon_swaps.length, 0);
});

test("specFromCatalogTheme maps preset and non-preset catalog themes", () => {
  const ios7 = mockCatalog.themes[0];
  const presetSpec = specFromCatalogTheme(ios7);
  assert.equal(presetSpec.id, "ios7-custom");
  assert.equal(presetSpec.light.background, "#ffffff");
  assert.equal(presetSpec.dark.background, "#0c0c0e");

  const customCatalogTheme = {
    ...ios7,
    id: "ocean-breeze",
    name: "Ocean Breeze",
    preview_colors: {
      light: { background: "#f0f9ff", text: "#0c2d48" },
      dark: { background: "#081b29", text: "#e0f2fe" },
    },
  };
  const customSpec = specFromCatalogTheme(customCatalogTheme);
  assert.equal(customSpec.id, "ocean-breeze-custom");
  assert.equal(customSpec.light.background, "#f0f9ff");
  assert.equal(customSpec.dark.background, "#081b29");
});

test("catalog includes official v0.5.0 themes and glossy icons", () => {
  const themeIds = new Set((realCatalog.themes ?? []).map((t) => t.id));
  assert.ok(themeIds.has("ios7"));
  assert.ok(themeIds.has("ios26-glass"));
  assert.ok(themeIds.has("caesar-veridis"));
  if (fs.existsSync(catalogPath)) {
    assert.ok(themeIds.has("flat"));
    for (const ext of realCatalog.extensions) {
      assert.ok(ext.icon, `extension ${ext.id} missing icon in catalog.json`);
    }
    for (const game of realCatalog.games) {
      assert.ok(game.icon, `game ${game.id} missing icon in catalog.json`);
    }
    for (const app of realCatalog.apps) {
      assert.ok(app.icon, `app ${app.id} missing icon in catalog.json`);
    }
  }
});
