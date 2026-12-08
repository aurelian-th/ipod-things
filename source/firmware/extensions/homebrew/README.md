# Homebrew

Based on [patch out manifest sig check](https://github.com/lgreitis/osos-lab/commit/fd5d3678cbadada0abaff181643903b92ea7988a) by lgreitis in RepriseOS.

Lists apps and games from the RevisionOS folders and lets Apple's game runtime start them without an Apple signature. A package is a folder with the program, a `Manifest.plist` and an icon, built with the [eApp SDK](https://github.com/RevolaOS/eapp-sdk).

| Folder | Appears |
|---|---|
| `/Revision/Games/<id>/` | Extras > Games, with the built-in games and those from iTunes |
| `/Revision/Apps/<id>/` | Extras > Apps |

Apple keeps one games list and builds it once. Opening Apps sets the games list aside and builds one from `/Revision/Apps/`; leaving Apps frees it and puts the games list back, so Games is not scanned again. When disk mode ends Apple drops the list and builds it again from the stock folders and `/Revision/Games/`, reading every package's manifest once. The Apps count in the Extras pane is counted again with each build. The list is never rebuilt while a package runs.

Only a manifest at `/Revision/Games/<id>/Manifest.plist` or `/Revision/Apps/<id>/Manifest.plist` is read without its signature; the games under `iPod_Control/` keep Apple's check. The id is one folder name, without `\` or `:` and not starting with a dot. A package's data folder is `/Revision/Data/Games/<id>/` or `/Revision/Data/Apps/<id>/`: the host's game-data folder maps to it, its stats folder to `Stats/` and its shared-data folder to `Shared/` inside it, so nothing of a package lands under `iPod_Control/`. On another firmware the same package uses Apple's folders like any game. Ids share a namespace with Apple's games: a package with the id of a game under `iPod_Control/` takes that game's place in the list.

Turned off, the Apps row and the packages from both folders disappear once the list is built again, and the games from iTunes are as before.

| | |
|---|---|
| Default | on |
| Memory | image only; the ids of the listed folder while a list holds them, and the games list beside the apps one while Apps is open |
| Settings | none |
| Minimum SDK | 1.54 |
