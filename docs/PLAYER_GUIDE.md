# Capcom vs. SNK 2 EO: player guide

The original Xbox game, made into a native program for Windows, Linux and Android. It is not an emulator.
**You need your own copy of the USA disc.** No game files come with it.

## Install

You need a disc image of the USA version (`.iso` or `.xiso`), or a folder with the disc's files (the one with `default.xbe`).
The other regions' discs are refused with a message.

- **Windows 10 or 11 (64-bit).** Run `CvS2-Setup-<version>.exe`, choose a folder and your disc image. Or unpack
  `CvS2-v<version>-Windows-x64.zip` anywhere and start `cvs2_recomp.exe`: it finds a disc image in a `Game Files` folder beside it or
  beside itself, and otherwise asks for one. About 350 MB are copied, once.
- **Linux (64-bit, with Vulkan).** Make `CvS2-Recomp-<version>-x86_64.AppImage` executable and start it. It asks for the disc image, or
  finds one beside it. Its files go in a folder `CvS2Recomp` beside it.
- **Android 10 or later (64-bit ARM).** Open `CvS2-Recomp-<version>-Android.apk`, allow the install, start it and choose the disc image.

**Hi-res textures** (menus, portraits, stages and effects) are a download of their own: 442 MB for Windows and Linux, 366 MB for Android.
Nothing downloads them by itself: choose F1 > VIDEO > Hi-res textures in the game (MENU on Android), or tick them in Setup on Windows. They
come while you play, and the same line stops the download; what has come so far is kept. About 1.3 GB must be free while they install.
**Remove textures**, a button under the lines, deletes them again and frees the space.

**SD card** (Android). With a card in the device, the first start asks where the game files go, and MENU > GAME > Move to SD card moves them and
the hi-res textures there or back. Every file is checked before the original is deleted. Saves and settings always stay in the device.

Everything stays in the game's own folder: saves, settings and replays are in `data` (`recompdata` when
RecompLauncher installed it). To update, install or unpack the new version over the
old one, which keeps them. On Android, uninstalling deletes them.

## Controls

Xbox, PlayStation, Switch Pro and most other controllers work as they are. In a fight, with the standard AC-ISM controls:

| Controller | Fight | Keyboard |
|---|---|---|
| D-pad or left stick | move | arrow keys (stick: W A S D) |
| X, Y, RB or RT | light, medium, heavy punch | C, V, Q or 3 |
| A, B, LB or LT | light, medium, heavy kick | Z, X, E or 1 |
| Start, Back | start, taunt | Enter, Backspace |

**Change any of it** in the settings menu, CONTROLS. "Controls for" has three pages:

- **AC-ISM**: every button by itself, RB and RT, LB and LT, Back and both stick clicks too. Two buttons may do the same.
- **EO-ISM**: the same buttons, with punches and kicks (fixed or by pressure), the roll, the taunt and the eight special moves to choose from.
- **Sticks and D-pad**: what Start, the D-pad and the two sticks do, everywhere in the game. "Swap buttons" is here as well.

The settings menu itself keeps its own controls, so that a change can always be undone; "Default buttons" puts the page back. KEYS has the keyboard.

**Button icons** (CONTROLS): the game and its menus show the buttons of the controller or keyboard you are using, Xbox, PlayStation or Nintendo.
Auto follows what you pick up; or keep one kind for good.

On a touch screen the stick and buttons are on the screen, and disappear while you play with a controller. MENU > GAME > **Edit touch controls**
moves, sizes, removes and adds them, with a page for AC-ISM and one for EO-ISM. On EO-ISM's the arrows with a + are single special moves: add the ones
you use as buttons, and remove the special moves' stick if you don't need it. Upright and sideways are arranged apart.

Before a fight the game asks for **EO-ISM** or **AC-ISM**. AC-ISM is the six buttons above. EO-ISM is the Xbox version's easy way to play:
the left stick or the D-pad moves, RT punches, LT kicks, and how far you press them gives light, medium or heavy. The right stick does the
special moves, another one on each of its eight ways; **super combos** are on them too, once the gauge has enough for one: every
fighter has one on at least one of the eight, straight down for Ryu, Kyo or Terry, on the diagonals for Cammy, Chun-Li or M. Bison. Try all eight in Training. X rolls; the other buttons do nothing in the fight. On a touch screen LP, MP, HP (punches) and LK, MK, HK (kicks) stand there instead of the six buttons, with a second
stick for the special moves and ROLL above them. For the six buttons, pick AC-ISM.

| Key | What |
|---|---|
| **F1**, or Back + Start, or **MENU** on a touch screen | the settings menu |
| F2 | show or hide the room's panel beside the game |
| F9 | unlock everything |
| F10 | the bot plays for you, on or off |
| F11, Alt + Enter | full screen |

## Settings worth knowing

- **Xbox EO rules** (GAME): off by default. The fights then follow the Dreamcast version, which tournaments use: roll cancels work, and the
  damage and life changes of EO are undone. On: the Xbox game's own rules.
- **Unlock everything** (GAME): Shin Akuma, God Rugal, every stage and Groove Edit.
- **Render Scale, Upscaling, Sprite filter** (VIDEO): sharper pictures. Start with Original if a phone or an old PC is slow.
- **Hi-res textures** (VIDEO): downloads them, then switches them on and off. **Remove textures** deletes them.
- **Border** (VIDEO): the picture beside the 4:3 game. Your own pictures go in the `borders` folder.
- **Save every match** (REPLAYS): each VS Mode match is kept and can be watched again.

## Playing online

Versions 1.0 to 1.0.4 can play each other; a room says so when a version does not fit. Windows, Linux and Android play each other. All online play uses rollback.

**In a room** (F1 > ROOM). Type your name and the server's address, or search for servers, and join. Two play, the others wait in line and
watch, and everyone can chat. Several rooms means several servers; anyone can run one, see the server guide.

**Straight to a friend** (F1 > DIRECT). One hosts, the other types the host's address. The host must let UDP port 7100 through their router
and firewall. In a room that is not needed.

Online matches use tournament settings, and nothing has to be set up: the game's standard options, no handicap, and the Dreamcast's
rules with AC-ISM controls. The game goes straight to the groove and character select. A direct match is a Ratio Match on a random
stage. In a room, its operator decides the match type, the stages and the rules.

**Xbox Live through Insignia** (Windows). Start `Setup Insignia.exe` beside the game and follow it. You need your own Xbox's files and an
Insignia account. One console can be signed in on one device at a time. On Xbox Live the game always plays by its original EO rules.

## When something is wrong

- **"Not the supported version":** the disc image is not the USA version, or it is damaged.
- **No sound or picture, or it is slow:** update the graphics driver, then set Render Scale to Original and Sprite filter to Off.
- **"The game files are on an SD card that is not in this device":** put the card back and choose Try again, or set the game up again from
  your disc image. Your saves are not on the card.
- **Nobody can join you directly:** the firewall or the router blocks UDP port 7100. Use a room.
- **A room says your game is a different build:** update the game. Versions 1.0 to 1.0.4 can play each other.
- **Something went wrong:** F1 (MENU on Android) > GAME > **Report a problem**, best right after it happened, even while the game stands still.
  It puts the last logs in one file, `data\reports\cvs2-report-....zip` (Android: also in Downloads), and opens the page to write on: drag the
  file into it. Player names, room addresses and private settings are left out. Nothing is sent until you send it.
