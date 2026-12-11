[![Krinik Oblivion Mod Pack — the Imperial City on Lake Rumare](art/storefront/komp-cover.webp)](design/assets/KOMP_Wallpaper_1_v1_digitalart_4K_3840x2160.webp)

# Krinik Oblivion Mod Pack

<h3 align="center"><em>Krinik Mod Pack 0.1.0 for The Elder Scrolls IV: Oblivion Remastered Deluxe</em></h3>

<p align="center">
  <a href="README.md"><img src="https://img.shields.io/badge/Русский-C0392B?style=for-the-badge" alt="Русский"></a>
  &nbsp;
  <a href="README_en.md"><img src="https://img.shields.io/badge/English-2C7BE5?style=for-the-badge" alt="English"></a>
</p>

[![Pack version 0.1.0](https://img.shields.io/badge/Pack_version-0.1.0-FF1A8C.svg?style=flat-square)](docs/releases/0.1.0.md#english)
[![Oblivion Remastered 1.512.105.0](https://img.shields.io/badge/Oblivion_Remastered-1.512.105.0-brightgreen.svg?style=flat-square)](#install-and-play)
[![Full RU 1 + 80](https://img.shields.io/badge/Full_RU-1_%2B_80-8E44AD.svg?style=flat-square)](#two-editions)
[![Full EN 1 + 73](https://img.shields.io/badge/Full_EN-1_%2B_73-8E44AD.svg?style=flat-square)](#two-editions)

<p align="center">
  <a href="#two-editions">Editions</a> · <a href="#install-and-play">Installation</a> · <a href="#update-or-uninstall">Removal</a> · <a href="#in-game-feedback">Feedback</a> · <a href="docs/guide/KOMP-0.1.0-EN.pdf">Player’s guide (PDF)</a> · <a href="docs/releases/0.1.0.md#english">Release notes</a>
</p>

**Full pairs Krinik’s own KrinikOblivionManager with 73 source projects in English or 80 in Russian. Fixed Vanilla keeps the original gameplay and adds the unofficial patches and engine fixes. Both editions use the same Windows launcher.**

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

### Update or uninstall

Separate controls update the launcher and the pack. Manifest releases reuse matching local files. To remove Full, open «Настройки сборки» (Pack settings) → «Удалить сборку» (Remove pack), then choose Fixed Vanilla or a clean game. The installation journal records the originals that the launcher restores.

## Version 0.1.0

### In-game feedback

Full includes Krinik’s own **KrinikOblivionManager**. Select **Feedback** below the pack logo in the main menu. The launcher also has a feedback button beside About for either edition. Describe the issue, optionally collect logs, review the files and save a ZIP to attach to an email or GitHub issue.

![Krinik’s feedback action below the pack logo in the English main menu](art/storefront/feedback-menu-en.webp)

[Location in the launcher](art/storefront/feedback-launcher.webp) · [Manager source](mods/KrinikOblivionManager/)

Both language editions of Full installed on the primary game and reached the main menu through OBSE64. Fixed also passed Imperial Prison dialogue and save/load checks. The complete offline bundle has been verified locally. Public distribution of third-party components depends on authorized sources. Available downloads are listed under [Releases](https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/releases).

## Credits and feedback

[Krinik](https://github.com/MikalaiKryvusha) curates the pack. The guide links to the mod authors. When reporting an issue, include the game version, profile, language and the step that led to the problem. [Send feedback](https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/issues) · [Launcher source](launcher/) · [Design](design/)
