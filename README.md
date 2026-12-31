# CvS2-Recomp: Capcom vs. SNK 2 EO

<div align="center">

<img src="resources/readme/banner.jpg" alt="Capcom vs. SNK 2 EO Recomp: native on Windows, Linux and Android, with rollback online" width="100%">

**Capcom vs. SNK 2 EO (Original Xbox, USA), recompiled to a native program for Windows, Linux and Android.** Not an emulator: the game's own code runs directly on your CPU.

**[Get started](#get-started)** · **[Play online](#playing-online)** · **[Features](#features)** · **[Controls](docs/PLAYER_GUIDE.md#controls)** · **[Build it](docs/BUILDING.md)**

</div>

> [!IMPORTANT]
> **This repo has no game data.** You need your own copy of the USA disc. The repo does not contain the disc image, the game's files, `default.xbe`, the C code made from the game, or a built game.

## Get started

1. **Download** it from the [latest release](https://github.com/dalves408/CapVSnk2EO-XB/releases/latest):
   - **Windows 10 or 11:** `CvS2-Setup-<version>.exe`, or `CvS2-v<version>-Windows-x64.zip` to unpack yourself.
   - **Linux** (x86-64, with Vulkan): `CvS2-Recomp-<version>-x86_64.AppImage`. Make it executable and start it.
   - **Android** (10 or later, 64-bit ARM): `CvS2-Recomp-<version>-Android.apk`.
   - Or install it with [RecompLauncher](https://recomplauncher.com), which sets it up from your disc.
2. **Choose your disc image** (`.iso` or `.xiso`) or a folder with the game's files. The files are checked and copied once.
3. **Play.** Press **F1**, **Back + Start** on a controller, or **MENU** on a touch screen for the settings.

Everything the game makes stays in its own folder. The [player guide](docs/PLAYER_GUIDE.md) has the rest.

## Features

- **Rollback online** between Windows, Linux and Android: rooms with a line, spectators and chat, or straight to a friend.
- **Tournament settings by themselves:** an online match goes straight to the grooves and fighters, with the standard options and no handicap.
- **Dreamcast fight rules by default,** as in tournaments: roll cancels work, and EO's damage and life changes are undone. One switch brings back the Xbox EO rules. Every change is written down in [docs/RULES.md](docs/RULES.md).
- **Your controller, as it is:** Xbox, PlayStation, Switch Pro and most others, with rumble. Touch controls on phones and tablets.
- **Hi-res textures** for menus, portraits, stages and effects, downloaded and installed by the game or its Setup.
- **A sharper picture if you want it:** higher render scales, three sprite filters, six borders or your own.
- **Replays** of every VS match, a **bot** to train against or watch, and **unlock everything** as a switch.
- **Xbox Live through [Insignia](https://insignia.live)** on Windows, with your own console's files and account.

## Playing online

Press F1 and open **ROOM** for a room, or **DIRECT** to play a friend. Everyone needs the same version. Hosting a direct match needs UDP port 7100 open; a room usually needs nothing.

Anyone can run a room: the server is a small program for Windows, Linux, and 64-bit Raspberry Pi and Orange Pi. See the [server guide](lobby/packaging/README.md).

## Licence

This port's own code is under the GNU General Public License v3.0 ([LICENSE](LICENSE)). You may copy, change and share it under those terms; changed
versions you share must stay under the GPL v3 with their source available. Bundled components keep their own licences: see [CREDITS.md](CREDITS.md).

## Credits and legal

Capcom vs. SNK 2 EO is the property of Capcom and SNK. This project is unofficial and not affiliated with either company. Whose work it builds on: [CREDITS.md](CREDITS.md).
