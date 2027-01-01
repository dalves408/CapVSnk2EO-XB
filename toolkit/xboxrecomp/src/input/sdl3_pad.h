/**
 * Host gamepads through SDL3 (XBOX_INPUT_SDL3 on Windows, XBOX_POSIX_SDL3
 * on Linux and Android).
 *
 * Drop-in for the three XInput calls xinput_device.c makes: the same
 * XINPUT_STATE / XINPUT_VIBRATION / XINPUT_CAPABILITIES structures and
 * return codes, so the mapper, deadzones, RECOMP_PAD_* knobs and self-test
 * stay as they are. Any pad SDL knows as a gamepad works: Xbox, PlayStation
 * 3/4/5, Switch Pro and Joy-Con pairs, 8BitDo and the like.
 *
 * Buttons are by position (Xbox layout): the bottom face button is A, the
 * right one B, the left one X, the top one Y, whatever the pad prints on
 * them. Guide, touchpad (touch and click), share/misc and paddles are not
 * read. Up to 4 pads take ports 0-3 in the order they appear; when one is
 * unplugged the pads after it move down a port, so the pads in hand are
 * always players 1, 2, ... with no gap, and the next pad takes the lowest
 * free port.
 * All calls are safe from any thread.
 */
#ifndef XBOXRECOMP_SDL3_PAD_H
#define XBOXRECOMP_SDL3_PAD_H

#include <stdint.h>
#include "xinput_types.h"

#ifdef __cplusplus
extern "C" {
#endif

DWORD sdl3pad_get_state(DWORD port, XINPUT_STATE *st);
DWORD sdl3pad_set_state(DWORD port, XINPUT_VIBRATION *vib);
/* Shortest rumble in ms; a sooner stop is held to it (0 = off, the default). */
void sdl3pad_set_rumble_min_ms(int ms);
DWORD sdl3pad_get_caps(DWORD port, DWORD flags, XINPUT_CAPABILITIES *caps);
/* The kind of pad on a port, for the title's button prompts: XBOX_PAD_* (xinput_xbox.h); 0 = none. */
int sdl3pad_get_type(DWORD port);
/* Face buttons swapped for every pad: bit 0 A and B, bit 1 X and Y (a pad whose labels sit the other way). */
void sdl3pad_set_swap(int bits);

/* Asked at every read: 0 = the title is not in front, and its pads read as untouched (NULL, the default: always read). */
void sdl3pad_set_focus_check(int (*in_front)(void));

/* Pads another process reads (a title whose window belongs to another program, POSIX only): the one with the window calls
 * sdl3pad_publish every few milliseconds, the title's calls sdl3pad_use_remote once and then has no pads of its own. */
typedef struct {
    volatile uint32_t seq;                      /* odd while written */
    struct { uint32_t type, rumbles; XINPUT_STATE st; } pad[4];
    volatile uint32_t vib_n[4], vib[4];         /* the title's rumble: a count, and both motors */
    volatile uint32_t min_ms, swap;
} SdlPadShare;
void sdl3pad_use_remote(SdlPadShare *s);
void sdl3pad_publish(SdlPadShare *s);
/* Controls drawn on a touch screen: with `on` they are part of the first pad (or are it, when there is none). */
void sdl3pad_set_touch(int on, const XINPUT_GAMEPAD *g);
/* When a real pad last changed (SDL_GetTicks), 0: never; *n = how many there are. */
uint64_t sdl3pad_last_used(int *n);

#ifdef __cplusplus
}
#endif

#endif
