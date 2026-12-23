import type React from "react";
import revisionosMark from "../assets/revisionos-mark.svg";
import { useHeadingFocus } from "../hooks/useHeadingFocus";
import { ChoiceButton } from "./ui/ChoiceButton";
import { InstallerScreen } from "./ui/InstallerScreen";

interface IMainScreenProps {
  onInstall: () => void;
  onMigrate: () => void;
  onStore: () => void;
  onThemes?: () => void;
  onMusicSync?: () => void;
  onGames: () => void;
  onUninstall: () => void;
  installDisabled?: boolean;
  showExperimental?: boolean;
  updates: React.ReactNode;
}

const MainScreen: React.FC<IMainScreenProps> = ({
  onInstall,
  onMigrate,
  onStore,
  onThemes,
  onMusicSync,
  onGames,
  onUninstall,
  installDisabled,
  showExperimental,
  updates,
}) => {
  const { headingRef } = useHeadingFocus();

  return (
    <InstallerScreen.Root aria-labelledby="main-title">
      <img
        src={revisionosMark}
        alt=""
        aria-hidden="true"
        className="mx-auto mb-4 size-14 rounded-2xl shadow-md"
      />
      <InstallerScreen.Title id="main-title" ref={headingRef} tabIndex={-1}>
        Revision Manager
      </InstallerScreen.Title>
      <InstallerScreen.Description className="mt-3 max-w-135 text-[14px] leading-6">
        Install RevisionOS on your iPod Classic, manage extensions and homebrew, or sync lossless
        music and cover art in Disk Mode.
      </InstallerScreen.Description>
      <InstallerScreen.Actions className="mx-auto mt-7 grid w-full max-w-170 grid-cols-1 items-stretch gap-3 sm:grid-cols-2">
        <ChoiceButton
          title="Install or reapply RevisionOS"
          description="Set up core firmware, extensions, games, and apps from Apple 2.0.5 firmware."
          onClick={onInstall}
          disabled={installDisabled}
        />
        <ChoiceButton
          title="Migrate from RepriseOS or RevolaOS"
          description="Detect existing RepriseOS or RevolaOS installs, move files to /Revision/, and import selections."
          onClick={onMigrate}
          disabled={installDisabled}
        />
        <ChoiceButton
          title="Store and updates"
          description="Fetch GitHub catalog updates, update RevisionOS software, and install extensions and games."
          onClick={onStore}
          disabled={installDisabled}
        />
        <ChoiceButton
          title="Music sync"
          description="Drag and drop FLAC, Opus, Vorbis, WavPack, ALAC, MP3, and cover art without iTunes."
          onClick={onMusicSync ?? (() => {})}
          disabled={installDisabled || !onMusicSync}
        />
        <ChoiceButton
          title="Uninstall or restore"
          className="sm:col-span-2"
          description="Remove RevisionOS files in Disk Mode, view NOR backups, or restore stock Apple firmware."
          onClick={onUninstall}
          disabled={installDisabled}
        />
        {showExperimental && (
          <>
            <ChoiceButton
              title="Games (In the works)"
              description="In the works. Browse Click Wheel games, import local .ipg files, or manage homebrew."
              onClick={onGames}
              disabled={installDisabled}
            />
            <ChoiceButton
              title="Themes and Theme Maker (In the works)"
              description="In the works. Install themes or design and pack custom .rvt themes with live preview."
              onClick={onThemes ?? (() => {})}
              disabled={installDisabled || !onThemes}
            />
          </>
        )}
      </InstallerScreen.Actions>
      <div className="installer-well mx-auto mt-6 max-w-135 space-y-2 rounded-lg p-4 text-left text-[12px] leading-5 text-body">
        <p>
          <strong className="font-bold text-ink">RevisionOS folder layout:</strong>{" "}
          RevisionOS stores firmware, extensions, themes, and homebrew under{" "}
          <code className="text-ink">/Revision/</code> on your iPod (including{" "}
          <code className="text-ink">/Revision/Firmware/revision.bin</code>,{" "}
          <code className="text-ink">/Revision/Extensions/</code>, and{" "}
          <code className="text-ink">/Revision/Games/</code>). The dual-path bootloader also detects
          legacy <code className="text-ink">/Revola/</code> installs when migrating.
        </p>
        <p>
          <strong className="font-bold text-ink">Custom firmware build required:</strong> Extensions
          such as Hold Standby Clock, Silent Remote Volume, Car Audio, Lyrics, Native FLAC, and
          Folder Sync require the RevisionOS <code className="text-ink">revision.bin</code> core
          firmware build rather than upstream RevolaOS or RepriseOS binaries.
        </p>
      </div>
      {updates}
    </InstallerScreen.Root>
  );
};

export { MainScreen };
