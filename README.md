<div align="center">

<img src="resources/readme/banner.jpg" alt="Capcom vs. SNK 2 EO Recomp" width="100%">

# Capcom vs. SNK 2 EO Recomp

**The original Xbox game as a native program for Windows, Linux and Android, with rollback online.**<br>
Not an emulator: the game's own code runs directly on your processor.

**[Get started](#get-started)** · **[Features](#features)** · **[Play online](#play-online)** · **[Pictures](#a-sharper-picture)** · **[Run a room](#run-your-own-room)** · **[Build it](#build-it-yourself)** · **[Discord](https://discord.gg/3PEbG27wYU)**

</div>

> [!IMPORTANT]
> **You need your own copy of the USA Xbox disc.** No game files are in this repository or in the downloads.

<a id="get-started"></a>
<img src="resources/readme/h_start.jpg" alt="Get started" width="100%">

| | Download from the [latest release](https://github.com/dalves408/CapVSnk2EO-XB/releases/latest) | Then |
|---|---|---|
| **Windows** 10, 11 | `CvS2-Setup-<version>.exe`, or `CvS2-v<version>-Windows-x64.zip` | run Setup, or unpack the ZIP and start `cvs2_recomp.exe` |
| **Linux** x86-64, Vulkan | `CvS2-Recomp-<version>-x86_64.AppImage` | make it executable and start it |
| **Android** 10 or later, 64-bit ARM | `CvS2-Recomp-<version>-Android.apk` | allow the install and open it |

1. **Choose your disc image** (`.iso` or `.xiso`) or a folder with the disc's files. They are checked and copied once; your disc image is never changed.
2. **Play.** Capcom's Xbox Live update is already built in, so there is nothing to patch.
3. **Open the settings** with **F1**, **Back + Start** on a controller, or **MENU** on a touch screen.

It can also be installed with [RecompLauncher](https://recomplauncher.com). Everything else is in the [player guide](docs/PLAYER_GUIDE.md).

<a id="features"></a>
<img src="resources/readme/h_features.jpg" alt="Features" width="100%">

<img src="resources/readme/features.jpg" alt="Rollback netcode, online rooms, tournament rules, hi-res textures, modern video, replays, every control, everything unlocked. Windows, Linux, Android and a room server." width="100%">

<img src="resources/readme/fights.jpg" alt="Six fights: Ken and Terry, Chun-Li and Mai, Akuma and Iori, Sagat and Rugal, Morrigan and Nakoruru, Cammy and Yuri" width="100%">

- **Dreamcast fight rules by default,** the ones tournaments use: roll cancels work, and EO's damage and life changes are undone. One switch brings back the Xbox EO rules. [Every change is written down.](docs/RULES.md)
- **Every mode of the Xbox game,** with all 48 fighters and every stage.
- **A bot** with ten levels, to train against or to watch.

<a id="play-online"></a>
<img src="resources/readme/h_online.jpg" alt="Play online" width="100%">

<img src="resources/readme/online.jpg" alt="A match in an online room with its line and chat, the Room, Direct and Replays tabs of the settings menu" width="100%">

- **Rollback netcode,** and Windows, Linux and Android all play each other.
- **Rooms** (F1 > ROOM): two play, the others wait in line, watch and chat, also from a phone. The winner stays on.
- **Straight to a friend** (F1 > DIRECT): one hosts, the other types the address. The host needs UDP port 7100 open.
- **Tournament settings by themselves:** a match goes straight to the grooves and fighters, with the standard options and no handicap.
- **Xbox Live through [Insignia](https://insignia.live)** on Windows, with voice chat, using your own console's files and account.

Everyone in a match needs a version that plays with the others: 1.0 to 1.0.4 all do.

<a id="a-sharper-picture"></a>
<img src="resources/readme/h_picture.jpg" alt="A sharper picture" width="100%">

**Hi-res textures** for the menus, portraits, stages and effects. They are your choice, and nothing downloads by itself: get them in the settings menu or in Setup, switch them off when you like, and remove them from the same menu.

<img src="resources/readme/textures.jpg" alt="The character select with the original textures and with the hi-res pack" width="100%">

**Sprite filters** for the fighters: xBR, OmniScale and ScaleFX, with higher render scales and smooth upscaling.

<img src="resources/readme/filters.jpg" alt="Blanka without a filter, with xBR, with OmniScale and with ScaleFX" width="100%">

**Borders** for wide screens: six come with the game, and your own pictures work too.

<img src="resources/readme/borders.jpg" alt="The six borders: Blaze, Blue Flame, Embers, Rings of Light, Rivals and Steel" width="100%">

<a id="play-your-way"></a>
<img src="resources/readme/h_yours.jpg" alt="Play your way" width="100%">

**One menu for everything,** in the game, with a controller, a mouse, the keyboard or touch. Xbox, PlayStation, Switch Pro and most other controllers work as they are.

- **Every button can be changed by itself,** for AC-ISM and for EO-ISM: the triggers, Start, the D-pad and both sticks too.
- **The buttons on screen match what you play with:** Xbox, PlayStation, Nintendo or the keyboard. One setting keeps the kind you like.

<img src="resources/readme/settings.jpg" alt="The settings menu: the Game, Video, Controls and Keys tabs" width="100%">

**Unlock everything** with one switch, and watch **every VS match again** as a replay.

<img src="resources/readme/extras.jpg" alt="The character select with Shin Akuma and God Rugal, the Replays tab, and the Xbox Live settings" width="100%">

**Android phones, tablets and handhelds:** controllers, SD card support, and touch controls you arrange yourself. Move, size, remove or add each one, for AC-ISM and EO-ISM. With EO-ISM, a special move can have a button of its own.

<img src="resources/readme/android.jpg" alt="EO-ISM touch controls in a fight, the page that arranges them, the first start and moving the game files to an SD card, on Android" width="100%">

<a id="run-your-own-room"></a>
<img src="resources/readme/h_room.jpg" alt="Run your own room" width="100%">

<img src="resources/readme/server.jpg" alt="The room server's web page with the match, the people and the leaderboard, and its screens on a Raspberry Pi's LCD" width="100%">

The room server is one small program for Windows, Linux, and 64-bit Raspberry Pi and Orange Pi. It has a web page for the line, the chat, bans, statistics and ratings, can add bots to the room, and updates itself when you say so. There is a Docker image as well (`ghcr.io/dalves408/cvs2-lobby`, for PCs and ARM boards). Start with the [server guide](lobby/packaging/README.md).

<a id="build-it-yourself"></a>
<img src="resources/readme/h_build.jpg" alt="Build it yourself" width="100%">

The game's program is translated to C from your own disc, then compiled for each system. What you need and every step: [docs/BUILDING.md](docs/BUILDING.md).

## Licence

This port's own code is under the GNU General Public License v3.0 ([LICENSE](LICENSE)): you may copy, change and share it, and changed versions you share must stay under the GPL v3 with their source available. Bundled components keep their own licences: see [CREDITS.md](CREDITS.md).

## Credits and legal

A free fan project, not affiliated with or endorsed by Capcom or SNK. Capcom vs. SNK 2 EO and its characters are the property of Capcom and SNK; the screenshots show their game. Whose work this builds on: [CREDITS.md](CREDITS.md).
