import type { CustomThemeAppearanceSpec, CustomThemeSpec, ThemeItem } from "./storeLogic.ts";

export interface ThemeFontPreset {
  id: string;
  label: string;
  family: string;
  description: string;
}

export const THEME_FONT_PRESETS: ThemeFontPreset[] = [
  {
    id: "classic",
    label: "Myriad / Classic Sans",
    family: '"Lucida Grande", "Myriad Pro", "Helvetica Neue", Arial, sans-serif',
    description: "Stock iPod Classic clean humanist sans-serif.",
  },
  {
    id: "ios7",
    label: "Clean Sans (Lato / iOS)",
    family: '"Lato", "Helvetica Neue", "Segoe UI", -apple-system, Arial, sans-serif',
    description: "Clean modern humanist sans-serif (pairs with Lato.ttf on iPod).",
  },
  {
    id: "zune",
    label: "Zune Metro Sans",
    family: '"Segoe WP", "Segoe UI", "Lato", Arial, sans-serif',
    description: "Sleek Zune HD typographic sans-serif.",
  },
  {
    id: "chicago",
    label: "Chicago / Charcoal Retro",
    family: '"Charcoal", "Chicago", "Geneva", "Trebuchet MS", sans-serif',
    description: "Classic Macintosh / Disk Mode chunky UI look.",
  },
  {
    id: "serif",
    label: "Caesar Botanical Serif",
    family: '"Liberation Serif", Georgia, "Times New Roman", serif',
    description: "Editorial book serif (pairs with LiberationSerif.ttf on iPod).",
  },
  {
    id: "mono",
    label: "Pixel / Terminal Mono",
    family: '"Liberation Mono", Menlo, Monaco, Consolas, monospace',
    description: "Technical fixed-width monospace (pairs with LiberationMono.ttf).",
  },
];

export interface ThemeIconSlot {
  owner: string;
  asset: string;
  label: string;
  category: "System" | "Extensions";
}

export const THEME_ICON_SLOTS: ThemeIconSlot[] = [
  { owner: "revola", asset: "general", label: "Settings > General", category: "System" },
  { owner: "revola", asset: "display", label: "Settings > Display & Theme", category: "System" },
  { owner: "revola", asset: "audio", label: "Settings > Audio & Playback", category: "System" },
  { owner: "revola", asset: "optimize", label: "Settings > Performance", category: "System" },
  { owner: "revola", asset: "extensions", label: "Settings > Utilities / Extensions", category: "System" },
  { owner: "revola", asset: "developer", label: "Settings > Developer Options", category: "System" },
  { owner: "appearance", asset: "settings-appearance", label: "Appearance", category: "Extensions" },
  { owner: "appearance", asset: "settings-moon", label: "Dark Mode", category: "Extensions" },
  { owner: "appearance", asset: "settings-accent", label: "Accent Color", category: "Extensions" },
  { owner: "appearance", asset: "settings-theme", label: "Theme", category: "Extensions" },
  { owner: "iap2", asset: "settings-car", label: "Car Audio (iAP2)", category: "Extensions" },
  { owner: "flac", asset: "settings-flac", label: "FLAC Playback", category: "Extensions" },
  { owner: "foldersync", asset: "settings-foldersync", label: "Folder Sync", category: "Extensions" },
  { owner: "listening-stats", asset: "settings-stats", label: "Listening Stats", category: "Extensions" },
  { owner: "battery-percentage", asset: "settings-battery", label: "Battery Percentage", category: "Extensions" },
  { owner: "ambient-art", asset: "settings-ambient-art", label: "Ambient Art", category: "Extensions" },
  { owner: "cover-grid", asset: "settings-cover-grid", label: "Cover Grid", category: "Extensions" },
  { owner: "flat-cover", asset: "settings-flat-cover", label: "Flat Album Cover", category: "Extensions" },
  { owner: "night-shift", asset: "settings-night-shift", label: "Night Shift", category: "Extensions" },
  { owner: "equalizer", asset: "settings-eq", label: "Equalizer", category: "Extensions" },
  { owner: "recently-added", asset: "settings-recent", label: "Recently Added", category: "Extensions" },
  { owner: "starred-songs", asset: "settings-starred", label: "Starred Songs", category: "Extensions" },
  { owner: "split-artists", asset: "settings-split-artists", label: "Split Artists", category: "Extensions" },
];

export interface ThemePresetDefinition {
  id: string;
  name: string;
  tagline: string;
  fontPresetId: string;
  spec: CustomThemeSpec;
}

export const BUILTIN_THEME_PRESETS: ThemePresetDefinition[] = [
  {
    id: "ios7",
    name: "Flat iOS 7",
    tagline: "Crisp white/dark flat surfaces, hairline bars, and iOS 7 blue accent.",
    fontPresetId: "ios7",
    spec: {
      id: "my-ios7",
      name: "Flat iOS 7",
      light: {
        background: "#ffffff",
        text: "#111114",
        accent_fill: "#006ee6",
        accent_text: "#0062cc",
        on_accent: "#ffffff",
        selection: "#006ee6",
        cover_border: "#d1d1d6",
        icon_tint: "#0062cc",
        flat_selection: true,
        flat_now_playing: true,
        flat_icons: true,
        menu_covers_default: true,
        rounded_ui: true,
        glass_ui: false,
        no_split_screen: false,
        font_preset: "sans",
        status_bar_top: "#f8f8fa",
        status_bar_bottom: "#f2f2f6",
        status_bar_border: "#c8c7cc",
        status_bar_gloss: false,
        background_image_base64: null,
        icon_swaps: [],
      },
      dark: {
        background: "#0c0c0e",
        text: "#f2f2f7",
        accent_fill: "#006ee6",
        accent_text: "#5aa9ff",
        on_accent: "#ffffff",
        selection: "#006ee6",
        cover_border: "#2c2c2e",
        icon_tint: "#5aa9ff",
        flat_selection: true,
        flat_now_playing: true,
        flat_icons: true,
        menu_covers_default: true,
        rounded_ui: true,
        glass_ui: false,
        no_split_screen: false,
        font_preset: "sans",
        status_bar_top: "#1c1c1e",
        status_bar_bottom: "#161618",
        status_bar_border: "#38383a",
        status_bar_gloss: false,
        background_image_base64: null,
        icon_swaps: [],
      },
    },
  },
  {
    id: "ios26-glass",
    name: "iOS 26 Glass",
    tagline: "Frosted liquid-glass light & dark surfaces with specular sheen and reflections.",
    fontPresetId: "ios7",
    spec: {
      id: "my-ios26-glass",
      name: "iOS 26 Glass",
      light: {
        background: "#f2f6fc",
        text: "#101828",
        accent_fill: "#0066db",
        accent_text: "#005cc5",
        on_accent: "#ffffff",
        selection: "#0066db",
        cover_border: "#b8cbe2",
        icon_tint: "#005cc5",
        flat_selection: false,
        flat_now_playing: true,
        flat_icons: true,
        menu_covers_default: true,
        rounded_ui: true,
        glass_ui: true,
        no_split_screen: false,
        font_preset: "sans",
        status_bar_top: "#ecf4ff",
        status_bar_bottom: "#d2e0f2",
        status_bar_border: "#a8bcd6",
        status_bar_gloss: true,
        background_image_base64: null,
        icon_swaps: [],
      },
      dark: {
        background: "#0b111d",
        text: "#f0f5fc",
        accent_fill: "#0e6cd6",
        accent_text: "#5cb4ff",
        on_accent: "#ffffff",
        selection: "#0e6cd6",
        cover_border: "#2a3b55",
        icon_tint: "#5cb4ff",
        flat_selection: false,
        flat_now_playing: true,
        flat_icons: true,
        menu_covers_default: true,
        rounded_ui: true,
        glass_ui: true,
        no_split_screen: false,
        font_preset: "sans",
        status_bar_top: "#222e42",
        status_bar_bottom: "#121a28",
        status_bar_border: "#445c7c",
        status_bar_gloss: true,
        background_image_base64: null,
        icon_swaps: [],
      },
    },
  },
  {
    id: "caesar-veridis",
    name: "Caesar Veridis",
    tagline: "Forest-green botanical theme with mint-emerald highlights and editorial style.",
    fontPresetId: "serif",
    spec: {
      id: "caesar-veridis-custom",
      name: "Caesar Veridis",
      light: {
        background: "#f2f7f3",
        text: "#162e23",
        accent_fill: "#127c5a",
        accent_text: "#0f6a4d",
        on_accent: "#ffffff",
        selection: "#127c5a",
        cover_border: "#a8c7b5",
        icon_tint: "#0f6a4d",
        flat_selection: true,
        flat_now_playing: false,
        flat_icons: true,
        menu_covers_default: true,
        rounded_ui: false,
        glass_ui: false,
        no_split_screen: false,
        font_preset: "serif",
        status_bar_top: "#e2eee6",
        status_bar_bottom: "#cee0d4",
        status_bar_border: "#92b29e",
        status_bar_gloss: false,
        background_image_base64: null,
        icon_swaps: [],
      },
      dark: {
        background: "#21392f",
        text: "#f0f5f1",
        accent_fill: "#118260",
        accent_text: "#62e6ba",
        on_accent: "#ffffff",
        selection: "#118260",
        cover_border: "#3d6252",
        icon_tint: "#62e6ba",
        flat_selection: false,
        flat_now_playing: false,
        flat_icons: true,
        menu_covers_default: true,
        rounded_ui: false,
        glass_ui: false,
        no_split_screen: false,
        font_preset: "serif",
        status_bar_top: "#304c40",
        status_bar_bottom: "#20362d",
        status_bar_border: "#4e7262",
        status_bar_gloss: false,
        background_image_base64: null,
        icon_swaps: [],
      },
    },
  },
  {
    id: "zune",
    name: "Zune",
    tagline: "Zune HD obsidian dark and pearl light with magenta and sunset orange accents.",
    fontPresetId: "zune",
    spec: {
      id: "zune-custom",
      name: "Zune",
      light: {
        background: "#f7f6f4",
        text: "#161618",
        accent_fill: "#c8006a",
        accent_text: "#b80062",
        on_accent: "#ffffff",
        selection: "#c8006a",
        cover_border: "#d2ccd0",
        icon_tint: "#c8006a",
        flat_selection: true,
        flat_now_playing: true,
        flat_icons: true,
        menu_covers_default: true,
        rounded_ui: false,
        glass_ui: false,
        no_split_screen: false,
        font_preset: "zune",
        status_bar_top: "#f6f5f3",
        status_bar_bottom: "#f0efec",
        status_bar_border: "#d80073",
        status_bar_gloss: false,
        background_image_base64: null,
        icon_swaps: [],
      },
      dark: {
        background: "#0b0b0d",
        text: "#f4f4f6",
        accent_fill: "#d80073",
        accent_text: "#ff4da6",
        on_accent: "#ffffff",
        selection: "#d80073",
        cover_border: "#30282e",
        icon_tint: "#ff5c93",
        flat_selection: true,
        flat_now_playing: true,
        flat_icons: true,
        menu_covers_default: true,
        rounded_ui: false,
        glass_ui: false,
        no_split_screen: false,
        font_preset: "zune",
        status_bar_top: "#111114",
        status_bar_bottom: "#0d0d10",
        status_bar_border: "#d80073",
        status_bar_gloss: false,
        background_image_base64: null,
        icon_swaps: [],
      },
    },
  },
  {
    id: "classic-aqua",
    name: "Classic Aqua",
    tagline: "Glossy stock iPod Classic highlights with vibrant Aqua blue bars.",
    fontPresetId: "classic",
    spec: {
      id: "classic-aqua",
      name: "Classic Aqua",
      light: {
        background: "#ffffff",
        text: "#1c1c1e",
        accent_fill: "#236cc5",
        accent_text: "#1e5db0",
        on_accent: "#ffffff",
        selection: "#236cc5",
        cover_border: "#7e8183",
        icon_tint: "#1e5db0",
        flat_selection: false,
        flat_now_playing: false,
        flat_icons: false,
        menu_covers_default: true,
        status_bar_top: "#eef2f8",
        status_bar_bottom: "#c9d2df",
        status_bar_border: "#939eae",
        status_bar_gloss: true,
        background_image_base64: null,
        icon_swaps: [],
      },
      dark: {
        background: "#161618",
        text: "#efefef",
        accent_fill: "#0e6cd6",
        accent_text: "#48a6ff",
        on_accent: "#ffffff",
        selection: "#0e6cd6",
        cover_border: "#38383c",
        icon_tint: "#48a6ff",
        flat_selection: false,
        flat_now_playing: false,
        flat_icons: false,
        menu_covers_default: true,
        status_bar_top: "#2e3138",
        status_bar_bottom: "#181a1f",
        status_bar_border: "#444852",
        status_bar_gloss: true,
        background_image_base64: null,
        icon_swaps: [],
      },
    },
  },
];

export function slugifyThemeId(raw: string): string {
  const cleaned = raw
    .trim()
    .toLowerCase()
    .replace(/[^a-z0-9_-]+/g, "-")
    .replace(/^-+|-+$/g, "")
    .slice(0, 31);
  if (!cleaned || !/^[a-z0-9]/.test(cleaned)) {
    return "custom-theme";
  }
  return cleaned === "classic" ? "custom-classic" : cleaned;
}

export function hexToRgb(hex: string): [number, number, number] {
  const clean = hex.trim().replace(/^#/, "");
  if (clean.length === 3) {
    const r = Number.parseInt(clean[0] + clean[0], 16);
    const g = Number.parseInt(clean[1] + clean[1], 16);
    const b = Number.parseInt(clean[2] + clean[2], 16);
    return [Number.isNaN(r) ? 0 : r, Number.isNaN(g) ? 0 : g, Number.isNaN(b) ? 0 : b];
  }
  const r = Number.parseInt(clean.slice(0, 2), 16);
  const g = Number.parseInt(clean.slice(2, 4), 16);
  const b = Number.parseInt(clean.slice(4, 6), 16);
  return [Number.isNaN(r) ? 0 : r, Number.isNaN(g) ? 0 : g, Number.isNaN(b) ? 0 : b];
}

export function relativeLuminance(hex: string): number {
  const [r, g, b] = hexToRgb(hex).map((v) => {
    const s = v / 255;
    return s <= 0.03928 ? s / 12.92 : ((s + 0.055) / 1.055) ** 2.4;
  });
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

export function contrastRatio(fgHex: string, bgHex: string): number {
  const l1 = relativeLuminance(fgHex);
  const l2 = relativeLuminance(bgHex);
  const hi = Math.max(l1, l2);
  const lo = Math.min(l1, l2);
  return (hi + 0.05) / (lo + 0.05);
}

export function cloneThemeSpec(spec: CustomThemeSpec): CustomThemeSpec {
  return {
    id: spec.id,
    name: spec.name,
    light: spec.light ? { ...spec.light, icon_swaps: spec.light.icon_swaps.map((s) => ({ ...s })) } : null,
    dark: spec.dark ? { ...spec.dark, icon_swaps: spec.dark.icon_swaps.map((s) => ({ ...s })) } : null,
  };
}

export function specFromCatalogTheme(theme: ThemeItem): CustomThemeSpec {
  const preset = BUILTIN_THEME_PRESETS.find((p) => p.id === theme.id);
  if (preset) {
    const copy = cloneThemeSpec(preset.spec);
    copy.id = slugifyThemeId(`${theme.id}-custom`);
    copy.name = `${theme.name} Custom`;
    return copy;
  }
  const base = cloneThemeSpec(BUILTIN_THEME_PRESETS[0].spec);
  base.id = slugifyThemeId(`${theme.id}-custom`);
  base.name = `${theme.name} Custom`;
  const applyColors = (
    target: CustomThemeAppearanceSpec | null,
    colors: Record<string, string> | undefined,
  ) => {
    if (!target || !colors) return;
    if (colors.background) target.background = colors.background;
    if (colors.text) target.text = colors.text;
    if (colors.accent_fill) target.accent_fill = colors.accent_fill;
    if (colors.accent_text) target.accent_text = colors.accent_text;
    if (colors.on_accent) target.on_accent = colors.on_accent;
    if (colors.selection) target.selection = colors.selection;
    if (colors.cover_border) target.cover_border = colors.cover_border;
    if (colors.icon_tint) target.icon_tint = colors.icon_tint;
  };
  applyColors(base.light, theme.preview_colors?.light);
  applyColors(base.dark, theme.preview_colors?.dark);
  return base;
}
