# Credits

Capcom vs. SNK 2 EO is the property of Capcom and SNK. This project is unofficial and has nothing to do with either company. It contains no
game files; players use their own disc.

The port's own code is under the GNU General Public License v3.0 (`LICENSE`). What it includes from others keeps its own licence:

- [sp00nznet/xboxrecomp](https://github.com/sp00nznet/xboxrecomp): the recompilation toolkit this port's own copy started from (MIT;
  `toolkit/xboxrecomp/LICENSE` and `NOTICE`). Its sound and graphics chip code comes from [xemu](https://github.com/xemu-project/xemu) (LGPL 2.1 or later).
- [SDL](https://libsdl.org/): controllers, and on Linux and Android the window and sound (zlib licence).
- [CORE-MATH](https://core-math.gitlabpages.inria.fr/): mathematics that comes out the same on every PC, for online play (MIT).
- Sprite filters: OmniScale by Lior Halphon, ScaleFX by Sp00kyFox, xBR by Hyllian, from
  [libretro/slang-shaders](https://github.com/libretro/slang-shaders) (MIT each; notices in `src/sprite_filter.c`).
- [LZMA SDK](https://www.7-zip.org/sdk.html) by Igor Pavlov: unpacks the hi-res texture pack (public domain).
- [stb](https://github.com/nothings/stb) by Sean Barrett (public domain or MIT).
- [insignia-support](https://github.com/dalves408/insignia-support): Xbox Live through [Insignia](https://insignia.live) (MIT).
- Read for reference, no code taken: [gibletto/cvs2-naomi-dc](https://github.com/gibletto/cvs2-naomi-dc) (what the Dreamcast version does
  differently) and [mrbrainz/cvs2-decomp](https://github.com/mrbrainz/cvs2-decomp).
- The SuperCombo wiki and the GameFAQs guide writers, for the moves and the known differences between the versions.
