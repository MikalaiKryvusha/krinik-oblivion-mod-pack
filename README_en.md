[![Krinik Oblivion Mod Pack — the Imperial City on Lake Rumare](art/storefront/komp-cover.webp)](design/assets/KOMP_Wallpaper_1_v1_digitalart_4K_3840x2160.webp)

<h1 align="center">Krinik Oblivion Mod Pack</h1>
<p align="center"><strong>Version 0.1.0 for The Elder Scrolls IV: Oblivion Remastered Deluxe</strong></p>
<p align="center"><a href="README.md">Русский</a> · <b>English</b></p>
<p align="center"><a href="docs/guide/KOMP-0.1.0-EN.pdf"><b>Player’s guide (PDF)</b></a> · <a href="docs/releases/0.1.0.md#english">Version 0.1.0 notes</a> · <a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/releases">Release files</a> · <a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/issues">Feedback</a></p>

Your journey begins with a voice from the next cell in the Imperial Prison. Beyond the city gates, Bruma and Cheydinhal have new lighting, travellers carry torches, and extra map markers give you places to explore. Choose how much of Cyrodiil you want to change.

## Two editions

| | What changes | Languages |
|---|---|---|
| **Fixed Vanilla** | UORP and UORP Deluxe correct game data. OblivionPerfFix addresses engine issues. The original gameplay stays intact. | English and Russian |
| **Krinik’s Full pack** | The Fixed foundation plus lighting, character and armor textures, camera and map changes, quick keys and skill progression. This edition preserves Krinik’s December 10 selection. | 73 source projects in EN, 80 in RU |

English uses the game's original text and voices. Russian includes Segnetofaza’s translation and the SynthVoiceRu voice port; some characters still have English dialogue. See the [player’s guide](docs/guide/KOMP-0.1.0-EN.pdf) for all 80 projects, key bindings and known limitations.

## Install and play

1. The verified configuration is **Deluxe 1.512.105.0, build 237883**, on 64-bit Windows with Microsoft Edge WebView2 Runtime. Exit the game.
2. If you have the complete 0.1.0 offline bundle, extract the whole ZIP and run **`KrinikOblivion_0.1.0.exe`**. Keep `catalog.json` and `payload` beside it.
3. Check the detected folder, choose **«Установить сборку»** (Install pack) and select your edition and language. When installation finishes, choose **«Играть»** (Play). The launcher uses the regular game entry point for Fixed and OBSE64 for Full.

![Fixed Vanilla installation progress in the Windows launcher](art/storefront/launcher_progress.webp)

**Update or uninstall.** Separate controls update the launcher and the pack. Manifest releases reuse matching local files. To remove Full, open «Настройки сборки» (Pack settings) → «Удалить сборку» (Remove pack), then choose Fixed Vanilla or a clean game. The installation journal records the originals that the launcher restores.

## Version 0.1.0

### In-game feedback

Full includes Krinik’s own **KrinikOblivionManager**. Select **Feedback** below the pack logo in the main menu. The launcher also has a feedback button beside About for either edition. Describe the issue, optionally collect logs, review the files and save a ZIP to attach to an email or GitHub issue.

![Krinik’s feedback action below the pack logo in the English main menu](art/storefront/feedback-menu-en.webp)

[Location in the launcher](art/storefront/feedback-launcher.webp) · [Manager source](mods/KrinikOblivionManager/)

Both language editions of Full installed on the primary game and reached the main menu through OBSE64. Fixed also passed Imperial Prison dialogue and save/load checks. The complete offline bundle has been verified locally. Public distribution of third-party components depends on authorized sources. Available downloads are listed under [Releases](https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/releases).

## Credits and feedback

[Krinik](https://github.com/MikalaiKryvusha) curates the pack. The guide links to the mod authors. When reporting an issue, include the game version, profile, language and the step that led to the problem. [Send feedback](https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/issues) · [Launcher source](launcher/) · [Design](design/)
