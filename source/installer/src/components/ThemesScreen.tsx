import React from "react";
import { useHeadingFocus } from "../hooks/useHeadingFocus";
import { subscribeFileDrop } from "../lib/backend";
import { errorDetail } from "../lib/errors";
import {
  compileAndInstallTheme,
  detectIpodDrives,
  ejectIpodDrive,
  exportCustomTheme,
  fetchRevisionCatalog,
  installCatalogTheme,
  installFontFiles,
  installLocalRvtFiles,
  pickFontFiles,
  pickIpodDrive,
  pickRvtFiles,
  removeIpodTheme,
  scanIpodDrive,
} from "../lib/store";
import {
  type Catalog,
  type CustomIconSwap,
  type CustomThemeAppearanceSpec,
  type CustomThemeSpec,
  type InstalledTheme,
  type IpodDriveSummary,
  type IpodScan,
  type ThemeItem,
  formatBytes,
} from "../lib/storeLogic";
import {
  BUILTIN_THEME_PRESETS,
  THEME_FONT_PRESETS,
  THEME_ICON_SLOTS,
  cloneThemeSpec,
  contrastRatio,
  slugifyThemeId,
  specFromCatalogTheme,
} from "../lib/themeMaker";
import { InstallerScreen } from "./ui/InstallerScreen";
import "./workspace.css";

interface IThemesScreenProps {
  onBack: () => void;
}

type StudioView = "library" | "maker";
type MakerTab = "presets" | "colors" | "backgrounds" | "icons";
type PreviewScreenMode = "split_main" | "split_now_playing" | "submenu" | "now_playing";
type IpodShellColor = "silver" | "black" | "mint";

interface MiniPreviewPalette {
  background: string;
  text: string;
  selection: string;
  accent_fill?: string;
  accent_text?: string;
  on_accent?: string;
  status_bar_top?: string | null;
  status_bar_bottom?: string | null;
}

const MENU_PREVIEW_ITEMS = [
  "Music",
  "Photos",
  "Videos",
  "Extras",
  "Settings",
  "Shuffle Songs",
  "Now Playing",
];

const SUBMENU_PREVIEW_ITEMS = [
  { label: "Appearance", value: "On" },
  { label: "Dark Mode", value: "Auto" },
  { label: "Accent Color", value: "Blue" },
  { label: "Theme", value: "Custom" },
  { label: "Battery Percentage", value: "Near" },
  { label: "Listening Stats", value: "On" },
  { label: "FLAC Playback", value: "On" },
];

function basenameOfPath(path: string): string {
  const parts = path.split(/[\\/]/).filter(Boolean);
  return parts[parts.length - 1] ?? path;
}

function formatThemeCount(count: number): string {
  return `${count} ${count === 1 ? "theme" : "themes"}`;
}

function fileToDataUrl(file: File): Promise<string> {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => resolve(String(reader.result ?? ""));
    reader.onerror = () => reject(new Error(`Could not read ${file.name}`));
    reader.readAsDataURL(file);
  });
}

function paletteFromAppearance(a: CustomThemeAppearanceSpec | null | undefined): MiniPreviewPalette | null {
  if (!a) return null;
  return {
    background: a.background,
    text: a.text,
    selection: a.selection,
    accent_fill: a.accent_fill,
    accent_text: a.accent_text,
    on_accent: a.on_accent,
    status_bar_top: a.status_bar_top,
    status_bar_bottom: a.status_bar_bottom,
  };
}

function resolveThemePreviewColors(theme: ThemeItem): {
  light: MiniPreviewPalette | null;
  dark: MiniPreviewPalette | null;
} {
  const preset = BUILTIN_THEME_PRESETS.find((p) => p.id === theme.id);
  const presetLight = paletteFromAppearance(preset?.spec.light);
  const presetDark = paletteFromAppearance(preset?.spec.dark);

  const catLight = theme.preview_colors?.light;
  const catDark = theme.preview_colors?.dark;

  const light: MiniPreviewPalette | null = catLight
    ? {
        background: catLight.background ?? presetLight?.background ?? "#ffffff",
        text: catLight.text ?? presetLight?.text ?? "#111111",
        selection: catLight.selection ?? catLight.accent_fill ?? presetLight?.selection ?? "#006ee6",
        accent_fill: catLight.accent_fill ?? presetLight?.accent_fill,
        accent_text: catLight.accent_text ?? presetLight?.accent_text,
        on_accent: catLight.on_accent ?? presetLight?.on_accent ?? "#ffffff",
        status_bar_top: presetLight?.status_bar_top,
        status_bar_bottom: presetLight?.status_bar_bottom,
      }
    : presetLight;

  const dark: MiniPreviewPalette | null = catDark
    ? {
        background: catDark.background ?? presetDark?.background ?? "#121214",
        text: catDark.text ?? presetDark?.text ?? "#f2f2f7",
        selection: catDark.selection ?? catDark.accent_fill ?? presetDark?.selection ?? "#006ee6",
        accent_fill: catDark.accent_fill ?? presetDark?.accent_fill,
        accent_text: catDark.accent_text ?? presetDark?.accent_text,
        on_accent: catDark.on_accent ?? presetDark?.on_accent ?? "#ffffff",
        status_bar_top: presetDark?.status_bar_top,
        status_bar_bottom: presetDark?.status_bar_bottom,
      }
    : presetDark;

  return { light, dark };
}

const MiniThemeScreen: React.FC<{ label: string; palette: MiniPreviewPalette }> = ({
  label,
  palette,
}) => {
  const barTop = palette.status_bar_top ?? palette.background;
  const barBottom = palette.status_bar_bottom ?? palette.background;
  const selBg = palette.accent_fill
    ? `linear-gradient(180deg, ${palette.selection} 0%, ${palette.accent_fill} 100%)`
    : palette.selection;

  return (
    <div
      className="overflow-hidden rounded-md border border-[#8e99aa] shadow-xs"
      style={{ backgroundColor: palette.background, color: palette.text }}
    >
      <div
        className="flex items-center justify-between border-b border-black/15 px-2 py-0.5 text-[9px] font-bold"
        style={{ background: `linear-gradient(180deg, ${barTop} 0%, ${barBottom} 100%)` }}
      >
        <span>{label}</span>
        <span className="flex items-center gap-1">
          <span style={{ color: palette.accent_text ?? palette.selection }}>▶</span>
          <span className="inline-block h-[6px] w-[11px] rounded-[1px] border border-current/60 p-[1px]">
            <span className="block h-full w-3/4 bg-[#4cd964]" />
          </span>
        </span>
      </div>
      <div className="py-0.5 text-[9.5px] leading-tight font-semibold">
        <div
          className="flex items-center justify-between px-2 py-0.5"
          style={{ background: selBg, color: palette.on_accent ?? "#ffffff" }}
        >
          <span>Music</span>
          <span>&rsaquo;</span>
        </div>
        <div className="flex items-center justify-between px-2 py-0.5 opacity-80">
          <span>Settings</span>
          <span className="opacity-60">&rsaquo;</span>
        </div>
      </div>
    </div>
  );
};

const ContrastPill: React.FC<{ fg: string; bg: string; label: string }> = ({ fg, bg, label }) => {
  const ratio = contrastRatio(fg, bg);
  const ok = ratio >= 4.5;
  return (
    <span
      className={`rounded px-2 py-0.5 text-[10.5px] font-semibold tabular-nums ${
        ok ? "bg-[#e6f5ea] text-[#1e6a2a]" : "bg-[#fbe9e7] text-[#a3261d]"
      }`}
      title={`${label}: ${ratio.toFixed(2)}:1 (minimum 4.5:1 recommended)`}
    >
      {label}: {ratio.toFixed(1)}:1 {ok ? "✓" : "!"}
    </span>
  );
};

const ThemeTabIcon: React.FC<{ id: StudioView; active: boolean }> = ({ id, active }) => {
  const stroke = active ? "#62b6ff" : "#9aa1ac";
  return (
    <svg viewBox="0 0 24 24" width="20" height="20" aria-hidden="true">
      {id === "library" ? (
        <path
          d="M4 5.5A1.5 1.5 0 0 1 5.5 4h5A1.5 1.5 0 0 1 12 5.5v5a1.5 1.5 0 0 1-1.5 1.5h-5A1.5 1.5 0 0 1 4 10.5v-5Zm10 0A1.5 1.5 0 0 1 15.5 4h3A1.5 1.5 0 0 1 20 5.5v5a1.5 1.5 0 0 1-1.5 1.5h-3A1.5 1.5 0 0 1 14 10.5v-5Zm-10 9A1.5 1.5 0 0 1 5.5 13h13a1.5 1.5 0 0 1 1.5 1.5v4a1.5 1.5 0 0 1-1.5 1.5h-13A1.5 1.5 0 0 1 4 18.5v-4Z"
          fill="none"
          stroke={stroke}
          strokeWidth="1.8"
        />
      ) : (
        <path
          d="M12 3a9 9 0 1 0 0 18 1.6 1.6 0 0 0 1.5-2.1c-.3-.7-.1-1.4.6-1.7.6-.3 1.4-.2 2.2-.2A4.7 4.7 0 0 0 21 12.3 9 9 0 0 0 12 3Z"
          fill="none"
          stroke={stroke}
          strokeWidth="1.9"
        />
      )}
    </svg>
  );
};

export const ThemesScreen: React.FC<IThemesScreenProps> = ({ onBack }) => {
  const { headingRef } = useHeadingFocus();

  const [view, setView] = React.useState<StudioView>("library");
  const [makerTab, setMakerTab] = React.useState<MakerTab>("presets");
  const [catalog, setCatalog] = React.useState<Catalog | null>(null);
  const [drives, setDrives] = React.useState<IpodDriveSummary[]>([]);
  const [selectedRoot, setSelectedRoot] = React.useState("");
  const [scan, setScan] = React.useState<IpodScan | null>(null);
  const [loading, setLoading] = React.useState(true);
  const [busy, setBusy] = React.useState(false);
  const [statusMessage, setStatusMessage] = React.useState("");
  const [error, setError] = React.useState("");
  const [dragActive, setDragActive] = React.useState(false);
  const [pendingRvtPaths, setPendingRvtPaths] = React.useState<string[]>([]);

  // Theme Maker state
  const [spec, setSpec] = React.useState<CustomThemeSpec>(() =>
    cloneThemeSpec(BUILTIN_THEME_PRESETS[0].spec),
  );
  const [editMode, setEditMode] = React.useState<"light" | "dark">("light");
  const [previewMode, setPreviewMode] = React.useState<PreviewScreenMode>("split_main");
  const [selectedRow, setSelectedRow] = React.useState(4); // "Settings"
  const [shellColor, setShellColor] = React.useState<IpodShellColor>("silver");
  const [fontId, setFontId] = React.useState("ios7");
  const [iconQuery, setIconQuery] = React.useState("");
  const [autoReflectDefault, setAutoReflectDefault] = React.useState(true);

  React.useEffect(() => {
    if (!statusMessage) return;
    const t = window.setTimeout(() => setStatusMessage(""), 4000);
    return () => window.clearTimeout(t);
  }, [statusMessage]);

  const refreshAll = React.useCallback(
    async (explicitRoot?: string) => {
      setLoading(true);
      setError("");
      try {
        const [cat, found] = await Promise.all([
          fetchRevisionCatalog().catch(() => null),
          detectIpodDrives().catch(() => []),
        ]);
        if (cat) setCatalog(cat);
        setDrives(found);
        const target =
          explicitRoot ??
          (found.some((d) => d.root === selectedRoot) ? selectedRoot : found[0]?.root ?? "");
        setSelectedRoot(target);
        if (target) {
          const nextScan = await scanIpodDrive(target);
          setScan(nextScan);
        } else {
          setScan(null);
        }
      } catch (err) {
        setError(errorDetail(err));
      } finally {
        setLoading(false);
      }
    },
    [selectedRoot],
  );

  React.useEffect(() => {
    setPendingRvtPaths([]);
  }, [selectedRoot]);

  React.useEffect(() => {
    if (view !== "library" || busy || loading) {
      setDragActive(false);
      return;
    }
    let active = true;
    let unlisten: (() => void) | undefined;
    void subscribeFileDrop((event) => {
      if (!active) return;
      if (event.type === "enter" || event.type === "over") {
        setDragActive(true);
      } else if (event.type === "leave") {
        setDragActive(false);
      } else if (event.type === "drop") {
        setDragActive(false);
        if (event.paths.length === 0) return;
        const validPaths = event.paths.filter((p) => /\.rvt$/i.test(p.trim()));
        if (validPaths.length === 0) {
          setError("Please drop one or more .rvt theme files.");
          return;
        }
        setError("");
        setPendingRvtPaths((prev) => {
          const seen = new Set(prev);
          const merged = [...prev];
          for (const path of validPaths) {
            if (!seen.has(path)) {
              seen.add(path);
              merged.push(path);
            }
          }
          return merged;
        });
      }
    }).then((fn) => {
      if (active) {
        unlisten = fn;
      } else {
        fn();
      }
    });
    return () => {
      active = false;
      setDragActive(false);
      unlisten?.();
    };
  }, [view, busy, loading]);

  React.useEffect(() => {
    void refreshAll();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  const activeAppearance: CustomThemeAppearanceSpec =
    (editMode === "light" ? spec.light : spec.dark) ??
    spec.light ??
    spec.dark ??
    BUILTIN_THEME_PRESETS[0].spec.light!;

  const updateAppearance = (
    updater: (prev: CustomThemeAppearanceSpec) => CustomThemeAppearanceSpec,
  ) => {
    setSpec((prev) => {
      const current = prev[editMode];
      if (!current) return prev;
      return {
        ...prev,
        [editMode]: updater(current),
      };
    });
  };

  const toggleAppearanceEnabled = (mode: "light" | "dark", enabled: boolean) => {
    setSpec((prev) => {
      const other = mode === "light" ? prev.dark : prev.light;
      if (!enabled && !other) return prev; // Keep at least one appearance
      const fallback =
        mode === "light"
          ? BUILTIN_THEME_PRESETS[0].spec.light!
          : BUILTIN_THEME_PRESETS[0].spec.dark!;
      const next = {
        ...prev,
        [mode]: enabled ? prev[mode] ?? { ...fallback, icon_swaps: [] } : null,
      };
      if (!enabled && editMode === mode) {
        setEditMode(mode === "light" ? "dark" : "light");
      }
      return next;
    });
  };

  const handlePickDrive = async () => {
    try {
      const picked = await pickIpodDrive();
      if (picked) await refreshAll(picked.root);
    } catch (err) {
      setError(errorDetail(err));
    }
  };

  const handleEject = async () => {
    if (!selectedRoot) return;
    setBusy(true);
    setError("");
    try {
      const msg = await ejectIpodDrive(selectedRoot);
      setStatusMessage(msg);
      setSelectedRoot("");
      setScan(null);
      setDrives((prev) => prev.filter((d) => d.root !== selectedRoot));
    } catch (err) {
      setError(errorDetail(err));
    } finally {
      setBusy(false);
    }
  };

  const handleInstallCatalogTheme = async (theme: ThemeItem) => {
    if (!selectedRoot) {
      setError("Connect your iPod in Disk Mode or choose its drive folder first.");
      return;
    }
    setBusy(true);
    setError("");
    try {
      const installed = await installCatalogTheme(selectedRoot, theme);
      const updated = await scanIpodDrive(selectedRoot);
      setScan(updated);
      setStatusMessage(
        `Installed "${installed.name}" (${installed.file_name}) to /Revision/Themes/.`,
      );
    } catch (err) {
      setError(errorDetail(err));
    } finally {
      setBusy(false);
    }
  };

  const handleRemoveTheme = async (theme: InstalledTheme) => {
    if (!selectedRoot) return;
    setBusy(true);
    setError("");
    try {
      await removeIpodTheme(selectedRoot, theme.file_name);
      const updated = await scanIpodDrive(selectedRoot);
      setScan(updated);
      setStatusMessage(`Removed ${theme.file_name} from your iPod.`);
    } catch (err) {
      setError(errorDetail(err));
    } finally {
      setBusy(false);
    }
  };

  const handleImportRvtPicker = async () => {
    if (!selectedRoot) {
      setError("Connect your iPod in Disk Mode first to import .rvt themes.");
      return;
    }
    setBusy(true);
    setError("");
    try {
      const paths = await pickRvtFiles();
      if (paths.length === 0) return;
      const installed = await installLocalRvtFiles(selectedRoot, paths);
      const updated = await scanIpodDrive(selectedRoot);
      setScan(updated);
      setStatusMessage(`Installed ${formatThemeCount(installed.length)} onto your iPod.`);
    } catch (err) {
      setError(errorDetail(err));
    } finally {
      setBusy(false);
    }
  };

  const handleInstallPendingRvt = async () => {
    if (pendingRvtPaths.length === 0) return;
    if (!selectedRoot) {
      setError("Connect your iPod in Disk Mode first to import .rvt themes.");
      return;
    }
    setBusy(true);
    setError("");
    try {
      const installed = await installLocalRvtFiles(selectedRoot, pendingRvtPaths);
      const updated = await scanIpodDrive(selectedRoot);
      setScan(updated);
      setPendingRvtPaths([]);
      setStatusMessage(`Installed ${formatThemeCount(installed.length)} onto your iPod.`);
    } catch (err) {
      setError(errorDetail(err));
    } finally {
      setBusy(false);
    }
  };

  const handleInstallFonts = async () => {
    if (!selectedRoot) {
      setError("Connect your iPod in Disk Mode first to install .ttf/.otf fonts.");
      return;
    }
    setBusy(true);
    setError("");
    try {
      const paths = await pickFontFiles();
      if (paths.length === 0) return;
      const installed = await installFontFiles(selectedRoot, paths);
      setStatusMessage(
        `Installed ${installed.length} font file(s) to /Revision/Fonts/: ${installed.join(", ")}.`,
      );
    } catch (err) {
      setError(errorDetail(err));
    } finally {
      setBusy(false);
    }
  };

  const applyFontPreset = (nextFontId: string) => {
    setFontId(nextFontId);
    const rvtHint =
      nextFontId === "ios7"
        ? "sans"
        : nextFontId === "chicago"
          ? "retro"
          : nextFontId === "classic"
            ? null
            : nextFontId;
    setSpec((prev) => ({
      ...prev,
      light: prev.light ? { ...prev.light, font_preset: rvtHint } : null,
      dark: prev.dark ? { ...prev.dark, font_preset: rvtHint } : null,
    }));
  };

  const handlePackAndInstall = async () => {
    if (!selectedRoot) {
      setError("Connect your iPod in Disk Mode first, or use Export .rvt Package.");
      return;
    }
    setBusy(true);
    setError("");
    try {
      const cleanSpec: CustomThemeSpec = {
        ...spec,
        id: slugifyThemeId(spec.id || spec.name),
        name: spec.name.trim() || "Custom Theme",
      };
      const installed = await compileAndInstallTheme(selectedRoot, cleanSpec);
      const updated = await scanIpodDrive(selectedRoot);
      setScan(updated);
      setStatusMessage(
        `Packed and installed "${installed.name}" (${formatBytes(installed.bytes)}) to /Revision/Themes/${installed.file_name}.`,
      );
    } catch (err) {
      setError(errorDetail(err));
    } finally {
      setBusy(false);
    }
  };

  const handleExportRvt = async () => {
    setBusy(true);
    setError("");
    try {
      const cleanSpec: CustomThemeSpec = {
        ...spec,
        id: slugifyThemeId(spec.id || spec.name),
        name: spec.name.trim() || "Custom Theme",
      };
      const outPath = await exportCustomTheme(cleanSpec);
      if (outPath) {
        setStatusMessage(`Exported compiled theme to ${outPath}.`);
      }
    } catch (err) {
      setError(errorDetail(err));
    } finally {
      setBusy(false);
    }
  };

  const handleBackgroundDrop = async (files: FileList | null) => {
    if (!files || files.length === 0) return;
    const file = files[0];
    if (!file.type.startsWith("image/")) {
      setError("Please drop a PNG, JPEG, or WebP image for the background.");
      return;
    }
    try {
      const dataUrl = await fileToDataUrl(file);
      updateAppearance((prev) => ({ ...prev, background_image_base64: dataUrl }));
      setStatusMessage(`Applied background image "${file.name}" for ${editMode} mode.`);
    } catch (err) {
      setError(errorDetail(err));
    }
  };

  const handleIconFile = async (owner: string, asset: string, files: FileList | null) => {
    if (!files || files.length === 0) return;
    const file = files[0];
    if (!file.type.startsWith("image/")) {
      setError("Please choose a PNG, JPEG, or WebP icon image.");
      return;
    }
    try {
      const dataUrl = await fileToDataUrl(file);
      updateAppearance((prev) => {
        const filtered = prev.icon_swaps.filter((s) => !(s.owner === owner && s.asset === asset));
        const nextSwap: CustomIconSwap = {
          owner,
          asset,
          image_base64: dataUrl,
          auto_reflect: autoReflectDefault,
        };
        return { ...prev, icon_swaps: [...filtered, nextSwap] };
      });
      setStatusMessage(`Swapped icon for ${owner}/${asset}.`);
    } catch (err) {
      setError(errorDetail(err));
    }
  };

  const catalogThemes: ThemeItem[] = catalog?.themes ?? [];
  const installedThemes: InstalledTheme[] = scan?.themes ?? [];
  const installedIds = new Set(installedThemes.map((t) => t.id));
  const activeFont =
    THEME_FONT_PRESETS.find((f) => f.id === fontId) ?? THEME_FONT_PRESETS[0];

  const filteredIcons = THEME_ICON_SLOTS.filter((slot) => {
    const q = iconQuery.trim().toLowerCase();
    if (!q) return true;
    return (
      slot.label.toLowerCase().includes(q) ||
      slot.owner.toLowerCase().includes(q) ||
      slot.asset.toLowerCase().includes(q)
    );
  });

  const activeIconSwap = activeAppearance.icon_swaps[0] ?? null;

  const statusBarBg = activeAppearance.status_bar_gloss
    ? `linear-gradient(180deg, ${activeAppearance.status_bar_top ?? activeAppearance.background} 0%, ${activeAppearance.status_bar_bottom ?? activeAppearance.background} 52%, ${activeAppearance.status_bar_bottom ?? activeAppearance.background} 100%)`
    : `linear-gradient(180deg, ${activeAppearance.status_bar_top ?? activeAppearance.background} 0%, ${activeAppearance.status_bar_bottom ?? activeAppearance.background} 100%)`;

  const isGlassUi = Boolean(activeAppearance.glass_ui);
  const isRoundedUi = Boolean(activeAppearance.rounded_ui || activeAppearance.glass_ui);
  const isNoSplit = Boolean(activeAppearance.no_split_screen);

  const selectionBg = isGlassUi
    ? `linear-gradient(180deg, color-mix(in srgb, ${activeAppearance.selection} 76%, white) 0%, color-mix(in srgb, ${activeAppearance.selection} 84%, transparent) 100%)`
    : activeAppearance.flat_selection
      ? activeAppearance.selection
      : `linear-gradient(180deg, ${activeAppearance.accent_text} 0%, ${activeAppearance.selection} 55%, ${activeAppearance.accent_fill} 100%)`;

  const selectionRowStyle = (isSel: boolean): React.CSSProperties => ({
    background: isSel ? selectionBg : "transparent",
    color: isSel ? activeAppearance.on_accent : activeAppearance.text,
    borderRadius: isSel && isRoundedUi ? "6px" : "0px",
    marginLeft: isSel && isRoundedUi ? "3px" : "0px",
    marginRight: isSel && isRoundedUi ? "3px" : "0px",
    boxShadow:
      isSel && isGlassUi
        ? "inset 0 1px 0 rgba(255,255,255,0.48), inset 0 0 0 1px rgba(255,255,255,0.28)"
        : undefined,
  });

  const renderIpodPreview = () => {
    const bezelClass =
      shellColor === "black"
        ? "ipod-bezel-black"
        : shellColor === "mint"
          ? "ipod-bezel-mint"
          : "ipod-bezel-silver";
    const wheelClass =
      shellColor === "black"
        ? "ipod-clickwheel-dark text-[#b8bcc6]"
        : "ipod-clickwheel text-[#7d8490]";

    return (
      <div className="flex w-full flex-col items-center gap-2.5">
        {/* Preview screen mode switcher */}
        <div className="flex flex-wrap justify-center gap-1">
          {(
            [
              ["split_main", "Main"],
              ["split_now_playing", "Split"],
              ["submenu", "Menu"],
              ["now_playing", "Playing"],
            ] as const
          ).map(([id, label]) => (
            <button
              key={id}
              type="button"
              onClick={() => setPreviewMode(id)}
              className={`px-2 py-0.5 text-[10.5px] font-semibold ${
                previewMode === id ? "store-btn-blue" : "store-btn-silver"
              }`}
            >
              {label}
            </button>
          ))}
        </div>

        {/* Physical iPod Classic Mockup */}
        <div
          className={`${bezelClass} flex w-[244px] flex-col items-center rounded-[24px] px-2.5 pt-3 pb-3.5 select-none`}
        >
          {/* 320x240 LCD Screen (scaled to 220x165 for crisp 4:3) */}
          <div
            className="ipod-screen-recess relative flex h-[165px] w-[220px] flex-col"
            style={{
              backgroundColor: activeAppearance.background,
              color: activeAppearance.text,
              fontFamily: activeFont.family,
            }}
          >
            {/* Status Bar */}
            <div
              className="flex h-[18px] shrink-0 items-center justify-between px-2 text-[9px] font-bold"
              style={{
                background: statusBarBg,
                borderBottom: `1px solid ${activeAppearance.status_bar_border ?? activeAppearance.cover_border}`,
              }}
            >
              <span className="truncate">
                {previewMode === "now_playing"
                  ? "Now Playing"
                  : previewMode === "submenu"
                    ? "Settings"
                    : "iPod"}
              </span>
              <span className="flex items-center gap-1.5">
                <span
                  className="inline-block text-[8px]"
                  style={{ color: activeAppearance.accent_text }}
                >
                  ▶
                </span>
                <span className="inline-flex h-[8px] w-[16px] items-center rounded-[1.5px] border border-current/60 p-[1px]">
                  <span className="block h-full w-[78%] rounded-[0.5px] bg-[#4cd964]" />
                </span>
              </span>
            </div>

            {/* Screen Body */}
            {previewMode === "split_main" || previewMode === "split_now_playing" ? (
              <div className={`grid min-h-0 flex-1 ${isNoSplit ? "grid-cols-1" : "grid-cols-2"}`}>
                {/* Left menu column */}
                <div
                  className={`flex flex-col ${isNoSplit ? "" : "border-r"}`}
                  style={{ borderColor: activeAppearance.cover_border }}
                >
                  {MENU_PREVIEW_ITEMS.map((item, idx) => {
                    const isSel = idx === selectedRow % MENU_PREVIEW_ITEMS.length;
                    return (
                      <button
                        key={item}
                        type="button"
                        onClick={() => setSelectedRow(idx)}
                        className="flex h-[20px] items-center justify-between px-2 text-left text-[9.5px] font-semibold"
                        style={selectionRowStyle(isSel)}
                      >
                        <span className="truncate">{item}</span>
                        <span className="text-[9px] opacity-80">›</span>
                      </button>
                    );
                  })}
                </div>

                {/* Right split column */}
                {!isNoSplit && (
                  <div
                    className="relative flex flex-col items-center justify-center overflow-hidden p-2 text-center"
                    style={{
                      backgroundColor: editMode === "dark" ? "#10161d" : "#e5eef9",
                      backgroundImage: activeAppearance.background_image_base64
                        ? `url(${activeAppearance.background_image_base64})`
                        : undefined,
                      backgroundSize: "cover",
                      backgroundPosition: "center",
                    }}
                  >
                    {previewMode === "split_now_playing" ? (
                      <div className="flex w-full flex-col items-center gap-1 rounded bg-black/35 px-2 py-1.5 text-white backdrop-blur-[1px]">
                        <div
                          className="flex size-12 items-center justify-center rounded border shadow"
                          style={{
                            borderColor: activeAppearance.cover_border,
                            background: `linear-gradient(135deg, ${activeAppearance.accent_fill}, #1a2436)`,
                          }}
                        >
                          <span className="text-[15px] font-bold">♫</span>
                        </div>
                        <div className="w-full text-left leading-tight">
                          <div className="truncate text-[8.5px] font-bold">All Day And Night</div>
                          <div className="truncate text-[7.5px] opacity-85">Jax Jones, Martin S…</div>
                          <div className="truncate text-[7.5px] opacity-70">Snacks (Supersize)</div>
                        </div>
                      </div>
                    ) : (
                      <div className="flex flex-col items-center">
                        {activeIconSwap ? (
                          <div className="flex flex-col items-center">
                            <img
                              src={activeIconSwap.image_base64}
                              alt="Custom icon"
                              className="size-10 object-contain drop-shadow"
                            />
                            {!activeAppearance.flat_icons && activeIconSwap.auto_reflect && (
                              <img
                                src={activeIconSwap.image_base64}
                                alt=""
                                aria-hidden="true"
                                className="-mt-1 size-10 scale-y-[-0.42] object-contain opacity-30 [mask-image:linear-gradient(to_bottom,rgba(0,0,0,0.8),transparent)]"
                              />
                            )}
                          </div>
                        ) : (
                          <div className="flex flex-col items-center">
                            <div
                              className="flex size-10 items-center justify-center rounded-xl text-[18px] font-bold shadow"
                              style={{
                                background: activeAppearance.icon_tint,
                                color: activeAppearance.on_accent,
                              }}
                            >
                              ⚙
                            </div>
                            {!activeAppearance.flat_icons && (
                              <div
                                className="mt-0.5 h-3 w-10 rounded-xl opacity-25 blur-[0.5px]"
                                style={{
                                  background: `linear-gradient(180deg, ${activeAppearance.icon_tint}, transparent)`,
                                }}
                              />
                            )}
                          </div>
                        )}
                        <span className="mt-1 rounded bg-black/25 px-1.5 py-0.5 text-[7.5px] font-semibold text-white">
                          {spec.name || "Custom Theme"}
                        </span>
                      </div>
                    )}
                  </div>
                )}
              </div>
            ) : previewMode === "submenu" ? (
              <div className="flex min-h-0 flex-1 flex-col">
                {SUBMENU_PREVIEW_ITEMS.map((row, idx) => {
                  const isSel = idx === selectedRow % SUBMENU_PREVIEW_ITEMS.length;
                  return (
                    <button
                      key={row.label}
                      type="button"
                      onClick={() => setSelectedRow(idx)}
                      className="flex h-[20px] items-center justify-between px-2.5 text-[9.5px] font-semibold"
                      style={selectionRowStyle(isSel)}
                    >
                      <span className="truncate">{row.label}</span>
                      <span
                        className="text-[8.5px]"
                        style={{
                          color: isSel
                            ? activeAppearance.on_accent
                            : activeAppearance.accent_text,
                        }}
                      >
                        {row.value} ›
                      </span>
                    </button>
                  );
                })}
              </div>
            ) : (
              /* Now Playing */
              <div className="flex min-h-0 flex-1 flex-col justify-between p-2">
                <div className="flex items-center gap-2">
                  <div className="flex flex-col items-center">
                    <div
                      className="flex size-[72px] items-center justify-center rounded-[3px] border text-[22px] font-bold shadow"
                      style={{
                        borderColor: activeAppearance.cover_border,
                        background: `linear-gradient(145deg, ${activeAppearance.accent_fill}, ${activeAppearance.accent_text})`,
                        color: activeAppearance.on_accent,
                        transform: activeAppearance.flat_now_playing
                          ? "none"
                          : "perspective(180px) rotateY(14deg)",
                      }}
                    >
                      ♫
                    </div>
                    {!activeAppearance.flat_now_playing && (
                      <div
                        className="mt-0.5 h-2.5 w-[68px] opacity-25"
                        style={{
                          background: `linear-gradient(180deg, ${activeAppearance.accent_fill}, transparent)`,
                        }}
                      />
                    )}
                  </div>
                  <div className="min-w-0 flex-1 space-y-0.5">
                    <div className="truncate text-[10.5px] font-bold">Digital Love</div>
                    <div className="truncate text-[8.5px] opacity-80">Daft Punk</div>
                    <div className="truncate text-[8.5px] opacity-65">Discovery</div>
                    <div
                      className="pt-0.5 text-[8.5px] font-semibold"
                      style={{ color: activeAppearance.accent_text }}
                    >
                      3 of 14 · FLAC 24/96
                    </div>
                  </div>
                </div>
                <div className="space-y-1">
                  <div
                    className="h-[7px] w-full overflow-hidden rounded-full border"
                    style={{
                      borderColor: activeAppearance.cover_border,
                      backgroundColor: editMode === "dark" ? "#26282e" : "#e5e7eb",
                    }}
                  >
                    <div
                      className="h-full w-[58%]"
                      style={{
                        background: activeAppearance.flat_now_playing
                          ? activeAppearance.accent_fill
                          : selectionBg,
                      }}
                    />
                  </div>
                  <div className="flex justify-between text-[7.5px] font-semibold opacity-75">
                    <span>2:51</span>
                    <span>-2:07</span>
                  </div>
                </div>
              </div>
            )}
          </div>

          {/* Click Wheel */}
          <div
            className={`${wheelClass} relative mt-3.5 flex size-[122px] items-center justify-center rounded-full`}
          >
            <button
              type="button"
              title="Cycle preview screen"
              onClick={() =>
                setPreviewMode((m) =>
                  m === "split_main"
                    ? "split_now_playing"
                    : m === "split_now_playing"
                      ? "submenu"
                      : m === "submenu"
                        ? "now_playing"
                        : "split_main",
                )
              }
              className="absolute top-2 cursor-pointer text-[8.5px] font-bold tracking-wider hover:opacity-100"
            >
              MENU
            </button>
            <button
              type="button"
              title="Previous menu item"
              onClick={() => setSelectedRow((r) => Math.max(0, r - 1))}
              className="absolute left-2.5 cursor-pointer text-[10px] font-bold"
            >
              ⏮
            </button>
            <button
              type="button"
              title="Next menu item"
              onClick={() => setSelectedRow((r) => (r + 1) % 7)}
              className="absolute right-2.5 cursor-pointer text-[10px] font-bold"
            >
              ⏭
            </button>
            <button
              type="button"
              title="Toggle Light / Dark preview"
              onClick={() => {
                const next = editMode === "light" ? "dark" : "light";
                if (spec[next]) setEditMode(next);
              }}
              className="absolute bottom-2 cursor-pointer text-[9.5px] font-bold"
            >
              ⏯
            </button>
            <button
              type="button"
              title="Select / open submenu"
              onClick={() =>
                setPreviewMode((m) => (m === "submenu" ? "now_playing" : "submenu"))
              }
              className={`${bezelClass} size-[44px] cursor-pointer rounded-full border`}
              aria-label="Center button"
            />
          </div>
        </div>

        {/* Faceplate & Light/Dark quick switches */}
        <div className="flex w-full flex-wrap items-center justify-between gap-1.5 text-[10.5px]">
          <div className="flex items-center gap-1">
            {(
              [
                ["silver", "Silver", "#d5dae2"],
                ["black", "Black", "#2c3037"],
                ["mint", "Mint", "#89b885"],
              ] as const
            ).map(([id, label, swatch]) => (
              <button
                key={id}
                type="button"
                onClick={() => setShellColor(id)}
                className={`inline-flex items-center gap-1 px-1.5 py-0.5 font-semibold ${
                  shellColor === id ? "store-btn-blue" : "store-btn-silver"
                }`}
              >
                <span
                  className="inline-block size-2 rounded-full border border-black/25"
                  style={{ backgroundColor: swatch }}
                />
                {label}
              </button>
            ))}
          </div>

          <div className="flex items-center gap-1">
            <button
              type="button"
              disabled={!spec.light}
              onClick={() => setEditMode("light")}
              className={`px-2 py-0.5 font-semibold ${
                editMode === "light" ? "store-btn-blue" : "store-btn-silver"
              }`}
            >
              Light
            </button>
            <button
              type="button"
              disabled={!spec.dark}
              onClick={() => setEditMode("dark")}
              className={`px-2 py-0.5 font-semibold ${
                editMode === "dark" ? "store-btn-blue" : "store-btn-silver"
              }`}
            >
              Dark
            </button>
          </div>
        </div>
      </div>
    );
  };

  return (
    <InstallerScreen.Root
      aria-labelledby="themes-title"
      className="relative flex h-full min-h-0 flex-1 flex-col text-left"
    >
      <div className="store-shell relative flex min-h-0 flex-1 flex-col">
        {/* iOS 6 Store Navbar */}
        <header className="store-navbar flex shrink-0 flex-wrap items-center justify-between gap-2 px-3.5 py-2">
          <div className="flex min-w-0 items-center gap-2.5">
            <button
              type="button"
              onClick={onBack}
              className="store-nav-btn px-3 py-1 text-[12px] font-semibold"
            >
              &lsaquo; Back
            </button>
            <span
              className="store-squircle inline-flex size-7 shrink-0 items-center justify-center text-white"
              style={{ background: "linear-gradient(180deg, #f3a154 0%, #cf651c 100%)" }}
              aria-hidden="true"
            >
              <svg viewBox="0 0 24 24" width="14" height="14" className="relative z-10">
                <path
                  d="M12 3a9 9 0 1 0 0 18 1.6 1.6 0 0 0 1.5-2.1c-.3-.7-.1-1.4.6-1.7.6-.3 1.4-.2 2.2-.2A4.7 4.7 0 0 0 21 12.3 9 9 0 0 0 12 3Z"
                  fill="none"
                  stroke="currentColor"
                  strokeWidth="2"
                />
              </svg>
            </span>
            <div className="flex min-w-0 flex-wrap items-center gap-2">
              <h1
                id="themes-title"
                ref={headingRef}
                tabIndex={-1}
                className="store-nav-title text-[15px] font-bold tracking-tight outline-none"
              >
                Themes
              </h1>
              <span
                className="max-w-[190px] truncate rounded bg-black/25 px-2 py-0.5 text-[11px] font-medium text-white/95"
                title={
                  scan
                    ? `${selectedRoot} · ${formatThemeCount(installedThemes.length)}`
                    : "No iPod in Disk Mode"
                }
              >
                {scan
                  ? `${selectedRoot} · ${formatThemeCount(installedThemes.length)}`
                  : "No iPod in Disk Mode"}
              </span>
            </div>
          </div>

          <div className="flex flex-wrap items-center gap-1.5">
            {drives.length > 1 && (
              <select
                aria-label="Select iPod drive"
                value={selectedRoot}
                onChange={(e) => void refreshAll(e.target.value)}
                className="max-w-[165px] rounded-md border border-[#3c4c63] bg-white/95 px-2 py-1 text-[11px] text-[#1d2430] outline-none"
              >
                {drives.map((d) => (
                  <option key={d.root} value={d.root}>
                    {d.label} ({d.root})
                  </option>
                ))}
              </select>
            )}
            <button
              type="button"
              disabled={busy}
              onClick={() => void handlePickDrive()}
              className="store-nav-btn px-2.5 py-1 text-[11px] font-semibold"
            >
              Choose iPod...
            </button>
            {selectedRoot && (
              <button
                type="button"
                disabled={busy}
                onClick={() => void handleEject()}
                className="store-nav-btn px-2.5 py-1 text-[11px] font-semibold"
              >
                Eject
              </button>
            )}
            <button
              type="button"
              disabled={busy || loading}
              onClick={() => void refreshAll()}
              className="store-nav-btn px-2.5 py-1 text-[11px] font-semibold"
            >
              Refresh
            </button>
          </div>
        </header>

        {/* Pinstriped Main Workspace */}
        <div className="store-pinstripe relative flex min-h-0 flex-1 flex-col overflow-hidden">
          {/* Floating Status / Error Banner */}
          {(statusMessage || error) && (
            <div className="pointer-events-none absolute top-2.5 right-3 left-3 z-20 flex flex-col items-end gap-1.5 text-[12px]">
              {statusMessage && (
                <div
                  role="status"
                  className="pointer-events-auto flex w-full max-w-2xl items-center justify-between gap-2 rounded-md border border-[#6ca875] bg-[#eaf7ec] px-3 py-1.5 text-[#1b5424] shadow-md"
                >
                  <span className="min-w-0 flex-1">{statusMessage}</span>
                  <button
                    type="button"
                    aria-label="Dismiss status message"
                    onClick={() => setStatusMessage("")}
                    className="shrink-0 cursor-pointer px-1 text-[14px] leading-none font-bold opacity-70 hover:opacity-100"
                  >
                    &times;
                  </button>
                </div>
              )}
              {error && (
                <div
                  role="alert"
                  className="pointer-events-auto flex w-full max-w-2xl items-center justify-between gap-2 rounded-md border border-[#cf7b75] bg-[#fceceb] px-3 py-1.5 text-[#941f18] shadow-md"
                >
                  <span className="min-w-0 flex-1">{error}</span>
                  <button
                    type="button"
                    aria-label="Dismiss error"
                    onClick={() => setError("")}
                    className="shrink-0 cursor-pointer px-1 text-[14px] leading-none font-bold opacity-70 hover:opacity-100"
                  >
                    &times;
                  </button>
                </div>
              )}
            </div>
          )}

          <div className="ws-scroll min-h-0 flex-1 overflow-y-auto p-3.5">
            {view === "library" ? (
              <div className="mx-auto max-w-5xl space-y-4">
                {/* Drag and drop .rvt install zone */}
                <div
                  data-active={dragActive}
                  onDragOver={(e) => e.preventDefault()}
                  onDrop={(e) => e.preventDefault()}
                  className="ws-dropzone flex flex-col gap-2.5 px-4 py-3"
                >
                  <div className="flex flex-wrap items-center justify-between gap-3">
                    <div className="min-w-0 flex-1">
                      <h2 className="text-[13px] font-bold text-[#1d2430]">
                        Import custom{" "}
                        <code className="rounded bg-[#eef2f7] px-1 font-mono text-[11.5px]">
                          .rvt
                        </code>{" "}
                        themes
                      </h2>
                      <p className="mt-0.5 text-[11.5px] text-[#526074]">
                        Drop theme files here to review them before installing.
                      </p>
                    </div>
                    <button
                      type="button"
                      disabled={busy || !selectedRoot}
                      onClick={() => void handleImportRvtPicker()}
                      className="store-btn-silver shrink-0 px-3 py-1.5 text-[11.5px] font-semibold"
                    >
                      Import .rvt file...
                    </button>
                  </div>
                  {pendingRvtPaths.length > 0 && (
                    <div className="flex flex-wrap items-center justify-between gap-2 rounded-md border border-[#b9c6d8] bg-[#f4f7fc] px-3 py-2 text-[11.5px]">
                      <div
                        className="min-w-0 flex-1 truncate font-medium text-[#1d2430]"
                        title={pendingRvtPaths.map(basenameOfPath).join(", ")}
                      >
                        {pendingRvtPaths.length === 1
                          ? `Ready to install: ${basenameOfPath(pendingRvtPaths[0])}`
                          : `Ready to install ${pendingRvtPaths.length} files: ${basenameOfPath(pendingRvtPaths[0])} + ${pendingRvtPaths.length - 1} more`}
                      </div>
                      <div className="flex shrink-0 items-center gap-1.5">
                        <button
                          type="button"
                          disabled={busy || !selectedRoot}
                          onClick={() => void handleInstallPendingRvt()}
                          className="store-btn-blue px-2.5 py-1 text-[11px] font-bold"
                        >
                          Install
                        </button>
                        <button
                          type="button"
                          disabled={busy}
                          onClick={() => setPendingRvtPaths([])}
                          className="store-btn-silver px-2.5 py-1 text-[11px] font-semibold"
                        >
                          Cancel
                        </button>
                      </div>
                    </div>
                  )}
                </div>

                {/* Installed on iPod */}
                <section>
                  <h3 className="store-section-header mb-1.5 px-1 text-[12px] font-bold">
                    Installed on iPod ({installedThemes.length})
                  </h3>
                  {!scan ? (
                    <div className="store-group p-3.5 text-[12px] leading-relaxed text-[#526074]">
                      Connect your iPod in Disk Mode to view, install, or remove{" "}
                      <code className="rounded bg-[#eef2f7] px-1 font-mono text-[11px] text-[#1d2430]">
                        /Revision/Themes/*.rvt
                      </code>{" "}
                      files. You can still design and export custom{" "}
                      <code className="rounded bg-[#eef2f7] px-1 font-mono text-[11px] text-[#1d2430]">
                        .rvt
                      </code>{" "}
                      themes offline in Theme Maker.
                    </div>
                  ) : installedThemes.length === 0 ? (
                    <div className="store-group p-3.5 text-[12px] leading-relaxed text-[#526074]">
                      No external themes installed yet. Classic Light &amp; Dark are built into{" "}
                      <code className="rounded bg-[#eef2f7] px-1 font-mono text-[11px] text-[#1d2430]">
                        appearance.rvx
                      </code>
                      . Pick a theme below or create one in Theme Maker.
                    </div>
                  ) : (
                    <div className="store-group divide-y divide-[#e2e6ec]">
                      {installedThemes.map((t) => (
                        <div
                          key={t.file_name}
                          className="flex items-center justify-between gap-3 px-3.5 py-2.5"
                        >
                          <div className="min-w-0">
                            <div className="flex flex-wrap items-center gap-2">
                              <span className="text-[13px] font-bold text-[#1d2430]">
                                {t.name}
                              </span>
                              <code className="rounded bg-[#eef2f7] px-1.5 py-0.5 font-mono text-[10.5px] text-[#475366]">
                                {t.file_name}
                              </code>
                              {t.appearances.map((a) => (
                                <span
                                  key={a}
                                  className="rounded bg-[#e7f0fb] px-1.5 py-0.5 text-[10px] font-semibold text-[#22518a]"
                                >
                                  {a}
                                </span>
                              ))}
                            </div>
                            <p className="mt-0.5 text-[11px] text-[#5f6b7d] tabular-nums">
                              {formatBytes(t.bytes)}
                            </p>
                          </div>
                          <button
                            type="button"
                            disabled={busy}
                            onClick={() => void handleRemoveTheme(t)}
                            className="store-btn-red shrink-0 px-2.5 py-1 text-[11px] font-bold"
                          >
                            Remove
                          </button>
                        </div>
                      ))}
                    </div>
                  )}
                </section>

                {/* Official RevisionOS Themes */}
                <section>
                  <h3 className="store-section-header mb-1.5 px-1 text-[12px] font-bold">
                    Official RevisionOS themes
                  </h3>
                  <div className="grid grid-cols-1 gap-3 min-[680px]:grid-cols-2">
                    {(catalogThemes.length > 0
                      ? catalogThemes
                      : BUILTIN_THEME_PRESETS.map((p): ThemeItem => ({
                          id: p.id,
                          name: p.name,
                          author: "0xAu",
                          version: "1.0",
                          appearances: ["light", "dark"],
                          description: p.tagline,
                          preview_colors: {
                            light: {
                              background: p.spec.light?.background ?? "#ffffff",
                              text: p.spec.light?.text ?? "#111111",
                              selection: p.spec.light?.selection ?? "#006ee6",
                            },
                            dark: {
                              background: p.spec.dark?.background ?? "#121214",
                              text: p.spec.dark?.text ?? "#f2f2f7",
                              selection: p.spec.dark?.selection ?? "#006ee6",
                            },
                          },
                          file: `Themes/${p.id}.rvt`,
                          bytes: 55000,
                          sha256: "",
                          url: `https://raw.githubusercontent.com/aurelian-th/ipod-things/main/Themes/${p.id}.rvt`,
                        }))
                    ).map((theme) => {
                      const isInstalled = installedIds.has(theme.id);
                      const { light: lightCols, dark: darkCols } = resolveThemePreviewColors(theme);
                      return (
                        <div key={theme.id} className="store-group flex flex-col justify-between p-3.5">
                          <div>
                            <div className="flex items-start justify-between gap-2">
                              <div className="min-w-0">
                                <div className="flex items-center gap-2">
                                  <h4 className="truncate text-[13.5px] font-bold text-[#18202c]">
                                    {theme.name}
                                  </h4>
                                  {isInstalled && (
                                    <span className="rounded bg-[#e6f5ea] px-1.5 py-0.5 text-[10px] font-semibold text-[#1e6a2a]">
                                      Installed
                                    </span>
                                  )}
                                </div>
                                <p className="mt-0.5 text-[11px] text-[#5f6b7d] tabular-nums">
                                  v{theme.version} · {theme.author} · {formatBytes(theme.bytes)}
                                </p>
                              </div>
                              <div className="flex shrink-0 gap-1">
                                {theme.appearances.map((a) => (
                                  <span
                                    key={a}
                                    className="rounded bg-[#eef2f7] px-1.5 py-0.5 text-[10px] font-semibold text-[#465266]"
                                  >
                                    {a}
                                  </span>
                                ))}
                              </div>
                            </div>

                            {/* Dual Light/Dark mini iPod screen previews */}
                            {(lightCols || darkCols) && (
                              <div className="mt-2.5 grid grid-cols-2 gap-2">
                                {lightCols && <MiniThemeScreen label="Light" palette={lightCols} />}
                                {darkCols && <MiniThemeScreen label="Dark" palette={darkCols} />}
                              </div>
                            )}

                            <p className="mt-2.5 text-[11.5px] leading-relaxed text-[#455164]">
                              {theme.description}
                            </p>
                          </div>

                          <div className="mt-3 flex flex-wrap items-center justify-end gap-2 border-t border-[#e2e6ec] pt-2.5">
                            <button
                              type="button"
                              onClick={() => {
                                setSpec(specFromCatalogTheme(theme));
                                setEditMode(
                                  theme.id === "caesar-veridis" || theme.id === "zune"
                                    ? "dark"
                                    : "light",
                                );
                                setShellColor(
                                  theme.id === "caesar-veridis"
                                    ? "mint"
                                    : theme.id === "zune"
                                      ? "black"
                                      : "silver",
                                );
                                setFontId(
                                  theme.id === "caesar-veridis"
                                    ? "serif"
                                    : theme.id === "zune"
                                      ? "zune"
                                      : "ios7",
                                );
                                setView("maker");
                              }}
                              className="store-btn-silver px-2.5 py-1 text-[11px] font-semibold"
                            >
                              Customize
                            </button>
                            <button
                              type="button"
                              disabled={busy || !selectedRoot || !theme.sha256}
                              onClick={() => void handleInstallCatalogTheme(theme)}
                              className={`px-3 py-1 text-[11px] font-bold ${
                                isInstalled ? "store-btn-silver" : "store-btn-blue"
                              }`}
                            >
                              {isInstalled ? "Reinstall" : "Install to iPod"}
                            </button>
                          </div>
                        </div>
                      );
                    })}
                  </div>
                </section>
              </div>
            ) : (
              /* Theme Maker Studio */
              <div className="mx-auto grid max-w-6xl grid-cols-1 gap-3.5 min-[760px]:grid-cols-[276px_minmax(0,1fr)]">
                {/* Left: Live iPod Hardware Mockup & Export Actions */}
                <div className="store-group flex flex-col items-center justify-between gap-3 self-start p-3">
                  {renderIpodPreview()}
                  <div className="w-full space-y-1.5 border-t border-[#e2e6ec] pt-2.5">
                    <button
                      type="button"
                      disabled={busy || !selectedRoot}
                      onClick={() => void handlePackAndInstall()}
                      className="store-btn-green w-full py-1.5 text-[12px] font-bold"
                    >
                      {busy ? "Packing .rvt..." : "Pack & Install to iPod"}
                    </button>
                    <button
                      type="button"
                      disabled={busy}
                      onClick={() => void handleExportRvt()}
                      className="store-btn-silver w-full py-1.5 text-[11.5px] font-semibold"
                    >
                      Export .rvt Package...
                    </button>
                  </div>
                </div>

                {/* Right: Studio Controls */}
                <div className="store-group flex min-h-0 flex-col overflow-hidden">
                  <div className="ws-subbar flex flex-wrap items-center justify-between gap-2 px-3 py-2">
                    <div className="flex flex-wrap gap-1" role="tablist" aria-label="Theme Maker sections">
                      {(
                        [
                          ["presets", "Presets & style"],
                          ["colors", "Colors & bar"],
                          ["backgrounds", "Backgrounds"],
                          ["icons", `Icons (${activeAppearance.icon_swaps.length})`],
                        ] as const
                      ).map(([tabId, label]) => (
                        <button
                          key={tabId}
                          type="button"
                          role="tab"
                          aria-selected={makerTab === tabId}
                          onClick={() => setMakerTab(tabId)}
                          className={`px-2.5 py-1 text-[11px] font-semibold ${
                            makerTab === tabId ? "store-btn-blue" : "store-btn-silver"
                          }`}
                        >
                          {label}
                        </button>
                      ))}
                    </div>
                    <span className="rounded bg-white/80 px-2 py-0.5 text-[10.5px] font-semibold text-[#465266] capitalize">
                      Editing {editMode}
                    </span>
                  </div>

                  <div className="ws-scroll flex-1 space-y-4 overflow-y-auto p-3.5 text-[12px]">
                    {makerTab === "presets" && (
                      <>
                        {/* Theme Identity */}
                        <div className="grid grid-cols-1 gap-3 sm:grid-cols-2">
                          <label className="block">
                            <span className="text-[11px] font-semibold text-[#475366]">
                              Theme name
                            </span>
                            <input
                              type="text"
                              value={spec.name}
                              onChange={(e) => {
                                const name = e.target.value;
                                setSpec((prev) => ({
                                  ...prev,
                                  name,
                                  id: slugifyThemeId(name),
                                }));
                              }}
                              maxLength={44}
                              className="mt-1 w-full rounded-md border border-[#96a0ae] bg-white px-2.5 py-1 text-[12px] text-[#1d2430] shadow-inner outline-none focus:border-[#2467da]"
                            />
                          </label>
                          <label className="block">
                            <span className="text-[11px] font-semibold text-[#475366]">
                              File name (without .rvt)
                            </span>
                            <input
                              type="text"
                              value={spec.id}
                              onChange={(e) =>
                                setSpec((prev) => ({ ...prev, id: slugifyThemeId(e.target.value) }))
                              }
                              maxLength={31}
                              className="mt-1 w-full rounded-md border border-[#96a0ae] bg-white px-2.5 py-1 font-mono text-[12px] text-[#1d2430] shadow-inner outline-none focus:border-[#2467da]"
                            />
                          </label>
                        </div>

                        {/* Presets */}
                        <div>
                          <p className="store-section-header mb-1.5 text-[11.5px] font-bold">
                            Start from a preset
                          </p>
                          <div className="grid grid-cols-2 gap-2">
                            {BUILTIN_THEME_PRESETS.map((preset) => (
                              <button
                                key={preset.id}
                                type="button"
                                onClick={() => {
                                  setSpec(cloneThemeSpec(preset.spec));
                                  setFontId(preset.fontPresetId);
                                  if (preset.id === "caesar-veridis") {
                                    setEditMode("dark");
                                    setShellColor("mint");
                                  } else if (preset.id === "zune") {
                                    setEditMode("dark");
                                    setShellColor("black");
                                  }
                                }}
                                className="cursor-pointer rounded-lg border border-[#b8c1ce] bg-[#f8f9fc] p-2.5 text-left transition hover:border-[#2467da] hover:bg-[#eef5ff]"
                              >
                                <div className="text-[12px] font-bold text-[#1d2430]">
                                  {preset.name}
                                </div>
                                <div className="mt-0.5 text-[10.5px] text-[#5f6b7d]">
                                  {preset.tagline}
                                </div>
                              </button>
                            ))}
                          </div>
                        </div>

                        {/* Appearances & Rendering Flags */}
                        <div className="grid grid-cols-1 gap-3 sm:grid-cols-2">
                          <div className="rounded-lg border border-[#c7cfd9] bg-[#f8f9fc] p-3">
                            <p className="store-section-header mb-2 text-[11px] font-bold">
                              Included appearances
                            </p>
                            <div className="space-y-1.5">
                              <label className="flex cursor-pointer items-center gap-2 text-[#1d2430]">
                                <input
                                  type="checkbox"
                                  checked={Boolean(spec.light)}
                                  onChange={(e) => toggleAppearanceEnabled("light", e.target.checked)}
                                  className="accent-[#2467da]"
                                />
                                <span>Light appearance pack</span>
                              </label>
                              <label className="flex cursor-pointer items-center gap-2 text-[#1d2430]">
                                <input
                                  type="checkbox"
                                  checked={Boolean(spec.dark)}
                                  onChange={(e) => toggleAppearanceEnabled("dark", e.target.checked)}
                                  className="accent-[#2467da]"
                                />
                                <span>Dark appearance pack</span>
                              </label>
                            </div>
                          </div>

                          <div className="rounded-lg border border-[#c7cfd9] bg-[#f8f9fc] p-3">
                            <p className="store-section-header mb-2 text-[11px] font-bold">
                              Rendering flags ({editMode})
                            </p>
                            <div className="space-y-1.5">
                              {(
                                [
                                  ["flat_selection", "Flat selection highlight bar"],
                                  ["flat_now_playing", "Flat Now Playing cover & bar"],
                                  ["flat_icons", "Flat icons (no floor reflection)"],
                                  ["menu_covers_default", "Menu cover art previews"],
                                  ["rounded_ui", "Rounded selection pills & covers"],
                                  ["glass_ui", "Translucent Liquid Glass bars & rim"],
                                  ["no_split_screen", "Classic 5G full-width menu (no split screen)"],
                                ] as const
                              ).map(([key, label]) => (
                                <label
                                  key={key}
                                  className="flex cursor-pointer items-center gap-2 text-[#1d2430]"
                                >
                                  <input
                                    type="checkbox"
                                    checked={Boolean(activeAppearance[key])}
                                    onChange={(e) =>
                                      updateAppearance((prev) => ({
                                        ...prev,
                                        [key]: e.target.checked,
                                      }))
                                    }
                                    className="accent-[#2467da]"
                                  />
                                  <span>{label}</span>
                                </label>
                              ))}
                            </div>
                          </div>
                        </div>

                        {/* System Font Preset */}
                        <div>
                          <div className="mb-2 flex flex-wrap items-center justify-between gap-2">
                            <p className="store-section-header text-[11.5px] font-bold">
                              System font
                            </p>
                            <button
                              type="button"
                              disabled={busy || !selectedRoot}
                              onClick={() => void handleInstallFonts()}
                              className="store-btn-silver px-2.5 py-1 text-[11px] font-semibold"
                            >
                              Install .ttf / .otf fonts...
                            </button>
                          </div>
                          <div className="grid grid-cols-1 gap-2 sm:grid-cols-2">
                            {THEME_FONT_PRESETS.map((f) => (
                              <button
                                key={f.id}
                                type="button"
                                onClick={() => applyFontPreset(f.id)}
                                className={`cursor-pointer rounded-lg border px-3 py-2 text-left transition ${
                                  fontId === f.id
                                    ? "border-[#2467da] bg-[#eef5ff]"
                                    : "border-[#c7cfd9] bg-white hover:border-[#8e99aa]"
                                }`}
                              >
                                <div
                                  className="text-[12px] font-bold text-[#1d2430]"
                                  style={{ fontFamily: f.family }}
                                >
                                  {f.label}
                                </div>
                                <div className="mt-0.5 text-[10.5px] text-[#5f6b7d]">
                                  {f.description}
                                </div>
                              </button>
                            ))}
                          </div>
                        </div>
                      </>
                    )}

                    {makerTab === "colors" && (
                      <>
                        <div className="flex flex-wrap items-center gap-2 rounded-lg border border-[#c7cfd9] bg-[#f8f9fc] p-2.5">
                          <span className="store-section-header mr-1 text-[11px] font-bold">
                            Contrast check ({editMode})
                          </span>
                          <ContrastPill
                            fg={activeAppearance.text}
                            bg={activeAppearance.background}
                            label="Text / Bg"
                          />
                          <ContrastPill
                            fg={activeAppearance.on_accent}
                            bg={activeAppearance.selection}
                            label="Selected"
                          />
                          <ContrastPill
                            fg={activeAppearance.accent_text}
                            bg={activeAppearance.background}
                            label="Accent"
                          />
                        </div>

                        <div className="grid grid-cols-1 gap-2 sm:grid-cols-2">
                          {(
                            [
                              ["background", "Background"],
                              ["text", "Primary text"],
                              ["selection", "Selection bar"],
                              ["on_accent", "Text on selection"],
                              ["accent_fill", "Accent fill"],
                              ["accent_text", "Accent text"],
                              ["icon_tint", "Icon tint"],
                              ["cover_border", "Cover border"],
                            ] as const
                          ).map(([key, label]) => (
                            <label
                              key={key}
                              className="flex items-center justify-between gap-2 rounded-lg border border-[#c7cfd9] bg-white px-2.5 py-1.5"
                            >
                              <span className="text-[11.5px] font-semibold text-[#1d2430]">
                                {label}
                              </span>
                              <div className="flex items-center gap-1.5">
                                <input
                                  type="color"
                                  value={activeAppearance[key]}
                                  onChange={(e) =>
                                    updateAppearance((prev) => ({
                                      ...prev,
                                      [key]: e.target.value,
                                    }))
                                  }
                                  className="size-6 cursor-pointer rounded border border-[#96a0ae]"
                                />
                                <input
                                  type="text"
                                  value={activeAppearance[key]}
                                  onChange={(e) =>
                                    updateAppearance((prev) => ({
                                      ...prev,
                                      [key]: e.target.value,
                                    }))
                                  }
                                  className="w-[74px] rounded border border-[#96a0ae] bg-white px-1.5 py-0.5 font-mono text-[11px] text-[#1d2430] outline-none focus:border-[#2467da]"
                                />
                              </div>
                            </label>
                          ))}
                        </div>

                        <div className="rounded-lg border border-[#c7cfd9] bg-[#f8f9fc] p-3">
                          <div className="mb-2 flex items-center justify-between gap-2">
                            <span className="store-section-header text-[11px] font-bold">
                              Custom status bar ({editMode})
                            </span>
                            <label className="flex cursor-pointer items-center gap-1.5 text-[11.5px] text-[#1d2430]">
                              <input
                                type="checkbox"
                                checked={activeAppearance.status_bar_gloss}
                                onChange={(e) =>
                                  updateAppearance((prev) => ({
                                    ...prev,
                                    status_bar_gloss: e.target.checked,
                                  }))
                                }
                                className="accent-[#2467da]"
                              />
                              <span>Glossy glass sheen</span>
                            </label>
                          </div>
                          <div className="grid grid-cols-3 gap-2">
                            {(
                              [
                                ["status_bar_top", "Top"],
                                ["status_bar_bottom", "Bottom"],
                                ["status_bar_border", "Border"],
                              ] as const
                            ).map(([key, label]) => (
                              <label
                                key={key}
                                className="flex items-center gap-2 rounded-md border border-[#c7cfd9] bg-white px-2 py-1.5"
                              >
                                <input
                                  type="color"
                                  value={activeAppearance[key] ?? "#e8ecf2"}
                                  onChange={(e) =>
                                    updateAppearance((prev) => ({
                                      ...prev,
                                      [key]: e.target.value,
                                    }))
                                  }
                                  className="size-5 cursor-pointer rounded border border-[#96a0ae]"
                                />
                                <span className="text-[11px] font-semibold text-[#475366]">
                                  {label}
                                </span>
                              </label>
                            ))}
                          </div>
                        </div>
                      </>
                    )}

                    {makerTab === "backgrounds" && (
                      <div className="space-y-3.5">
                        <div
                          onDragOver={(e) => e.preventDefault()}
                          onDrop={(e) => {
                            e.preventDefault();
                            void handleBackgroundDrop(e.dataTransfer.files);
                          }}
                          className="ws-dropzone p-5 text-center"
                        >
                          <p className="text-[12.5px] font-bold text-[#1d2430]">
                            Drop a custom split-screen background image ({editMode})
                          </p>
                          <p className="mt-1 text-[11px] text-[#5f6b7d]">
                            Automatically cropped &amp; encoded to{" "}
                            <code className="font-mono">320×240</code> RGB565 (
                            <code className="font-mono">Background_LightBlue_Image</code>) with LZ
                            compression.
                          </p>
                          <label className="store-btn-blue mt-3 inline-flex cursor-pointer px-3.5 py-1.5 text-[11.5px] font-bold">
                            Choose image...
                            <input
                              type="file"
                              accept="image/png,image/jpeg,image/webp"
                              className="hidden"
                              onChange={(e) => void handleBackgroundDrop(e.target.files)}
                            />
                          </label>
                        </div>

                        {activeAppearance.background_image_base64 && (
                          <div className="flex items-center justify-between gap-3 rounded-lg border border-[#c7cfd9] bg-[#f8f9fc] p-3">
                            <div className="flex items-center gap-3">
                              <img
                                src={activeAppearance.background_image_base64}
                                alt="Custom background preview"
                                className="h-14 w-20 rounded-md border border-[#96a0ae] object-cover"
                              />
                              <div>
                                <div className="text-[12px] font-bold text-[#1d2430]">
                                  Custom 320×240 background active
                                </div>
                                <div className="mt-0.5 text-[11px] text-[#5f6b7d]">
                                  Packed into the {editMode} appearance as compressed RGB565.
                                </div>
                              </div>
                            </div>
                            <button
                              type="button"
                              onClick={() =>
                                updateAppearance((prev) => ({
                                  ...prev,
                                  background_image_base64: null,
                                }))
                              }
                              className="store-btn-red px-2.5 py-1 text-[11px] font-bold"
                            >
                              Remove
                            </button>
                          </div>
                        )}
                      </div>
                    )}

                    {makerTab === "icons" && (
                      <div className="space-y-3">
                        <div className="flex flex-wrap items-center justify-between gap-2">
                          <input
                            type="search"
                            placeholder="Filter system or extension icons..."
                            value={iconQuery}
                            onChange={(e) => setIconQuery(e.target.value)}
                            className="w-56 rounded-full border border-[#8e98a6] bg-white px-3 py-1 text-[11.5px] text-[#1d2430] shadow-inner outline-none focus:border-[#2467da]"
                          />
                          <label className="flex cursor-pointer items-center gap-2 text-[11px] font-semibold text-[#475366]">
                            <input
                              type="checkbox"
                              checked={autoReflectDefault}
                              onChange={(e) => setAutoReflectDefault(e.target.checked)}
                              className="accent-[#2467da]"
                            />
                            <span>Auto-generate Apple Classic floor reflection (78×121)</span>
                          </label>
                        </div>

                        <div className="divide-y divide-[#e2e6ec] overflow-hidden rounded-lg border border-[#c7cfd9] bg-white">
                          {filteredIcons.map((slot) => {
                            const existing = activeAppearance.icon_swaps.find(
                              (s) => s.owner === slot.owner && s.asset === slot.asset,
                            );
                            return (
                              <div
                                key={`${slot.owner}/${slot.asset}`}
                                onDragOver={(e) => e.preventDefault()}
                                onDrop={(e) => {
                                  e.preventDefault();
                                  void handleIconFile(slot.owner, slot.asset, e.dataTransfer.files);
                                }}
                                className="flex items-center justify-between gap-3 px-3 py-2 transition hover:bg-[#f5f7fb]"
                              >
                                <div className="flex min-w-0 items-center gap-2.5">
                                  <div className="flex size-10 shrink-0 items-center justify-center overflow-hidden rounded-lg border border-[#c7cfd9] bg-[#eef2f7]">
                                    {existing ? (
                                      <img
                                        src={existing.image_base64}
                                        alt={slot.label}
                                        className="size-8 object-contain"
                                      />
                                    ) : (
                                      <span className="text-[10px] font-semibold text-[#5f6b7d]">
                                        78×121
                                      </span>
                                    )}
                                  </div>
                                  <div className="min-w-0">
                                    <div className="truncate text-[12px] font-bold text-[#1d2430]">
                                      {slot.label}
                                    </div>
                                    <div className="truncate font-mono text-[10.5px] text-[#5f6b7d]">
                                      {slot.owner}/{slot.asset} · {slot.category}
                                    </div>
                                  </div>
                                </div>

                                <div className="flex shrink-0 items-center gap-1.5">
                                  {existing && (
                                    <>
                                      <label className="flex cursor-pointer items-center gap-1 text-[11px] text-[#475366]">
                                        <input
                                          type="checkbox"
                                          checked={existing.auto_reflect}
                                          onChange={(e) =>
                                            updateAppearance((prev) => ({
                                              ...prev,
                                              icon_swaps: prev.icon_swaps.map((s) =>
                                                s.owner === slot.owner && s.asset === slot.asset
                                                  ? { ...s, auto_reflect: e.target.checked }
                                                  : s,
                                              ),
                                            }))
                                          }
                                          className="accent-[#2467da]"
                                        />
                                        Reflect
                                      </label>
                                      <button
                                        type="button"
                                        onClick={() =>
                                          updateAppearance((prev) => ({
                                            ...prev,
                                            icon_swaps: prev.icon_swaps.filter(
                                              (s) =>
                                                !(s.owner === slot.owner && s.asset === slot.asset),
                                            ),
                                          }))
                                        }
                                        className="store-btn-red px-2 py-0.5 text-[11px] font-bold"
                                      >
                                        Reset
                                      </button>
                                    </>
                                  )}
                                  <label className="store-btn-silver cursor-pointer px-2.5 py-0.5 text-[11px] font-semibold">
                                    {existing ? "Replace..." : "Swap PNG..."}
                                    <input
                                      type="file"
                                      accept="image/png,image/jpeg,image/webp"
                                      className="hidden"
                                      onChange={(e) =>
                                        void handleIconFile(slot.owner, slot.asset, e.target.files)
                                      }
                                    />
                                  </label>
                                </div>
                              </div>
                            );
                          })}
                        </div>
                      </div>
                    )}
                  </div>
                </div>
              </div>
            )}
          </div>
        </div>

        {/* Bottom iOS 6 Store Tab Bar */}
        <nav
          aria-label="Theme workspace views"
          role="tablist"
          className="store-tabbar grid shrink-0 grid-cols-2 gap-1 px-2 py-1.5"
        >
          {(
            [
              { id: "library" as const, label: "Library" },
              { id: "maker" as const, label: "Theme Maker" },
            ] as const
          ).map((item) => {
            const active = view === item.id;
            return (
              <button
                key={item.id}
                type="button"
                role="tab"
                aria-selected={active}
                onClick={() => setView(item.id)}
                className={`relative flex cursor-pointer flex-col items-center justify-center gap-0.5 py-1 transition ${
                  active ? "store-tab-active" : "hover:bg-white/5"
                }`}
              >
                <ThemeTabIcon id={item.id} active={active} />
                <span
                  className={`text-[10px] font-semibold tracking-tight ${
                    active ? "text-[#78c1ff]" : "text-[#b6bcc6]"
                  }`}
                >
                  {item.label}
                </span>
              </button>
            );
          })}
        </nav>
      </div>
    </InstallerScreen.Root>
  );
};
