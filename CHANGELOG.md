# Changes

## 1.0.4

- Survival, and any other mode: the game could stand still for good on the screen between two fights (Linux and Android). Fixed.
- "Edit touch controls": the controls no longer creep up and left while you move one.
- "Report a problem" (settings menu, GAME) is on Windows and Linux too. It puts the logs in one file and opens the page to send it on. On Android the file is also in Downloads, with "Report on GitHub" among the apps. Names, room addresses and private settings are left out, and nothing is sent by itself.
- After a crash or a freeze, the next start says where its log can be sent from, and a report made while the game stands still shows where it hangs.
- When a graphics driver refuses a sprite filter, the fighters are drawn as with the filter off. Before, they were missing.
- Linux and Android: when the graphics driver refuses a shader or is slow with one, the log says which, how long it took and why.
- Players with 1.0 to 1.0.4 can play each other.

## 1.0.3

- Every button can be set by itself: RB and RT, LB and LT, Back and the stick clicks too. Before, RB and RT always did the same, and LB and LT.
- EO-ISM's buttons, Start, the D-pad and both sticks can be changed as well (settings menu, CONTROLS).
- The buttons shown in the game match what you play with: Xbox, PlayStation, Nintendo or the keyboard's keys. "Button icons" keeps one kind if you prefer.
- The settings menu shows your controller, with the chosen button lit.
- Touch controls with EO-ISM can be arranged too: "Edit touch controls" has a page for them. Move, size, remove or add each one, the special moves' stick included.
- Touch controls with EO-ISM: each special move can be a button of its own, with an arrow, instead of the stick or beside it. Add only the ones you use.
- Hi-res textures: nothing downloads them by itself any more, on Windows, Linux and Android. Get them in the settings menu, VIDEO; "Remove textures" there deletes them again.
- Players with 1.0, 1.0.1, 1.0.2 and 1.0.3 can play each other.

## 1.0.2

- The sprite filters work on Guile, Dhalsim, Sakura, Cammy, Morrigan, Dan and Rolento too. Their pictures are stored in another shape than the others', and the filter left them out.
- The sprite filters are faster: they work only where a fighter is.
- Touch controls with EO-ISM: light, medium and heavy punch and kick each have a button (LP MP HP, LK MK HK). Before there was only the hard punch and the hard kick.
- Touch controls with EO-ISM: the second stick has its diagonals, where many fighters have their super combos. They could not be done by touch before.
- Touch controls with EO-ISM: the buttons flickered, and a finger on the special moves' stick could be let go. Fixed.
- Touch controls, phone held upright: the picture stands a little higher where there is room, so that the second stick is not over it.
- EO-ISM: a controller's D-pad moves the fighter too, not only the left stick.
- Players with 1.0, 1.0.1 and 1.0.2 can play each other.

## 1.0.1

- The room server looks for new versions again: in 1.0 it did not know where to look. A 1.0 server has to be replaced by hand once; later ones can update from their web page.
- The room server as a Docker image for PCs and ARM boards, ghcr.io/dalves408/cvs2-lobby, with an Unraid template.
- Android: after leaving the app and coming back quickly, or after something covered it for a moment, the game stood still for good while the touch controls still moved. Fixed.
- Android: after the app had been left and opened again, the game could hang between two screens, and its sound break up. Fixed.
- Android: a problem report now has the game's logs in it.
- Players with 1.0 and 1.0.1 can play each other.

## 1.0

The first version.

- Capcom vs. SNK 2 EO (Xbox, USA) as a native program for Windows, Linux and Android, made from the game's own Xbox Live update.
- Rollback online between all three: rooms with a line, spectators and chat, and direct matches. They start with tournament settings and go straight to
  the grooves and fighters.
- Dreamcast fight rules by default, the Xbox EO rules as a switch.
- Settings menu: render scale, upscaling, sprite filters, borders, buttons and keys, touch controls.
- Replays of every VS match, a bot, and everything unlocked as a switch.
- Xbox Live through Insignia on Windows, with voice chat.
- The room server for Windows, Linux, Raspberry Pi and Orange Pi.
- Hi-res textures for menus, portraits, stages and effects: Setup, the first start or the settings menu downloads and installs them. One pack for PCs, one for Android.
- Android: the game files and textures can go on an SD card.
- The room server on a Raspberry Pi's Waveshare 1.3inch LCD HAT, in the game's look, sharing the screen with the other game servers there.
