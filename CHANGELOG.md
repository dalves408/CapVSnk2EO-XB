# Changes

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
