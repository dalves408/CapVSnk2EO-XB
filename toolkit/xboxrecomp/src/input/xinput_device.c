/**
 * Xbox Input Compatibility Layer
 *
 * Translates the Xbox controller API to a host gamepad backend.
 * Handles the structural differences between the Xbox gamepad
 * (analog buttons as bytes, separate trigger channels) and the host
 * (digital face buttons, trigger axes).
 *
 *   _WIN32 -> Windows XInput, or SDL3 with XBOX_INPUT_SDL3 (sdl3_pad.c)
 *   POSIX  -> SDL2 GameController, or SDL3 as on Windows with XBOX_POSIX_SDL3
 */

#include "xinput_xbox.h"
#include "keyboard.h"
#include "mkb_input.h"
#if !defined(_WIN32)        /* mkb_input.c is Win32 raw input */
#define mkb_enabled()   0
#define mkb_merge(p, s) 0
#endif
#include <stdlib.h>
#include <string.h>

/* Merge the keyboard on top of a pad on port 0 rather than only standing in
 * for a missing one.
 *
 * The first version put the keyboard behind XInput's failure, on the
 * assumption that with nothing plugged in the call would fail. It does
 * not: under Wine XInputGetState returns ERROR_SUCCESS and a gamepad
 * with every button at rest, so the fallback was unreachable and
 * pressing a key did nothing at all.
 *
 * Merging is also the better rule. A real pad keeps working -- its
 * buttons are already in pState and the keyboard only adds to them --
 * and there is no special case left to get wrong. */
static void keyboard_merge(XBOX_INPUT_STATE *pState)
{
    XBOX_INPUT_STATE kb;
    int i;

    if (!xbox_InputKeyboardPoll(&kb))
        return;
    pState->Gamepad.wButtons |= kb.Gamepad.wButtons;
    for (i = 0; i < 8; i++)
        if (kb.Gamepad.bAnalogButtons[i] > pState->Gamepad.bAnalogButtons[i])
            pState->Gamepad.bAnalogButtons[i] = kb.Gamepad.bAnalogButtons[i];
    if (kb.Gamepad.sThumbLX) pState->Gamepad.sThumbLX = kb.Gamepad.sThumbLX;
    if (kb.Gamepad.sThumbLY) pState->Gamepad.sThumbLY = kb.Gamepad.sThumbLY;
    if (kb.Gamepad.sThumbRX) pState->Gamepad.sThumbRX = kb.Gamepad.sThumbRX;
    if (kb.Gamepad.sThumbRY) pState->Gamepad.sThumbRY = kb.Gamepad.sThumbRY;
    /* The input layer records edges, so an unchanged packet number is
     * read as the same state and the press never happens. */
    pState->dwPacketNumber = kb.dwPacketNumber;
}

/* ======================================================================== */
#if defined(_WIN32) || defined(XBOX_POSIX_SDL3)
/* ====================  XInput backend  ================================== */
/* ======================================================================== */

#include "xinput_types.h"
#include <stdio.h>
#include <math.h>
#if defined(XBOX_INPUT_SDL3)
/* SDL3 in place of XInput (sdl3_pad.c): PlayStation, Switch and other pads
 * as well as Xbox ones. Same structures, so the rest of this file holds. */
#include "sdl3_pad.h"
#define XInputGetState        sdl3pad_get_state
#define XInputSetState        sdl3pad_set_state
#define XInputGetCapabilities sdl3pad_get_caps
#else
#pragma comment(lib, "xinput.lib")
#endif

/* ---- Controller layer (Xbox One / Series / 360 pads through XInput) ------
 *
 * Host XInput user n drives Xbox controller port n+1 (pad 0 = player 1, ...
 * pad 3 = player 4), see usb_gamepad.c / ohci.c for the USB side.
 *
 * Face buttons are analog on the original Xbox (A B X Y, 0..255 pressure);
 * XInput has them digital, so they read 0 or 255. LB/RB become Black/White
 * and the analog triggers stay triggers. Defaults can be reshuffled with
 *   RECOMP_PAD_MAP="lb=white,rb=black,lt=x"   (sources a b x y lb rb lt rt,
 *                                              destinations a b x y black
 *                                              white lt rt, or none)
 * Other knobs:
 *   RECOMP_PAD_DEADZONE=N        radial stick deadzone in raw units (0..32767);
 *                                default 7849 left / 8689 right (XInput's
 *                                own), 0 turns it off
 *   RECOMP_PAD_TRIGGER_DZ=N      trigger values below N read 0 (default 30)
 *   RECOMP_PAD_STICK_DPAD=0      do not mirror the left stick onto the D-pad
 *                                (default on: fighting games and menus are
 *                                happy with either)
 *   RECOMP_PAD_DEBUG=1           log pad connect/disconnect and the report
 *                                bytes sent to the game (usb_gamepad.c)
 *   RECOMP_PAD_FAKE="n:from-to,..."  pretend pad n is connected (idle) between
 *                                two times in ms (test aid, no hardware)
 *   RECOMP_PAD_SELFTEST=1        run the mapper on synthetic XInput states and
 *                                log PASS/FAIL (xbox_InputSelfTest)
 */
static BOOL  g_controller_connected[XBOX_MAX_CONTROLLERS] = { FALSE };
static DWORD g_last_packet[XBOX_MAX_CONTROLLERS] = { 0 };

static int    s_cfg_done;
static int    s_dz_left = 7849, s_dz_right = 8689, s_trig_dz = 30;
static int    s_stick_dpad = 1;
static int    s_debug;
static signed char s_map[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };  /* a b x y lb rb lt rt -> dest */

typedef struct { int port; DWORD from, to; } FakeWin;
static FakeWin s_fake[8];
static int     s_nfake;

/* Injected states for the self-test. */
static XINPUT_STATE s_inject[XBOX_MAX_CONTROLLERS];
static int          s_inject_on[XBOX_MAX_CONTROLLERS];

static int dest_by_name(const char *p, size_t n)
{
    static const char *names[] = { "a", "b", "x", "y", "black", "white", "lt", "rt" };
    int i;
    for (i = 0; i < 8; i++)
        if (strlen(names[i]) == n && _strnicmp(p, names[i], n) == 0)
            return i;
    if (n == 4 && _strnicmp(p, "none", 4) == 0)
        return -1;
    return -2;
}

static int src_by_name(const char *p, size_t n)
{
    static const char *names[] = { "a", "b", "x", "y", "lb", "rb", "lt", "rt" };
    int i;
    for (i = 0; i < 8; i++)
        if (strlen(names[i]) == n && _strnicmp(p, names[i], n) == 0)
            return i;
    return -1;
}

static void cfg_load(void)
{
    const char *e;
    if (s_cfg_done)
        return;
    s_cfg_done = 1;
    if ((e = getenv("RECOMP_PAD_DEADZONE")) && *e) {
        s_dz_left = s_dz_right = atoi(e);
        if (s_dz_left < 0) s_dz_left = s_dz_right = 0;
        if (s_dz_left > 30000) s_dz_left = s_dz_right = 30000;
    }
    if ((e = getenv("RECOMP_PAD_TRIGGER_DZ")) && *e)
        s_trig_dz = atoi(e);
    if ((e = getenv("RECOMP_PAD_STICK_DPAD")) && *e)
        s_stick_dpad = atoi(e) != 0;
    s_debug = (e = getenv("RECOMP_PAD_DEBUG")) && *e && *e != '0';
    if ((e = getenv("RECOMP_PAD_MAP")) && *e) {
        while (*e) {
            const char *eq, *end;
            int s, d;
            while (*e == ' ' || *e == ',') e++;
            if (!*e) break;
            eq = strchr(e, '=');
            end = e;
            while (*end && *end != ',') end++;
            if (eq && eq < end) {
                s = src_by_name(e, (size_t)(eq - e));
                d = dest_by_name(eq + 1, (size_t)(end - eq - 1));
                if (s >= 0 && d >= -1)
                    s_map[s] = (signed char)d;
                else
                    fprintf(stderr, "  [PAD] bad RECOMP_PAD_MAP entry ignored\n");
            }
            e = end;
        }
    }
    if ((e = getenv("RECOMP_PAD_FAKE")) && *e) {
        while (*e && s_nfake < 8) {
            int port = atoi(e);
            const char *c = strchr(e, ':');
            const char *dash = c ? strchr(c, '-') : NULL;
            const char *end = strchr(e, ',');
            FakeWin *f = &s_fake[s_nfake];
            if (!c) break;
            f->port = port;
            f->from = (DWORD)atol(c + 1);
            f->to = (dash && (!end || dash < end) && dash[1] >= '0' && dash[1] <= '9')
                        ? (DWORD)atol(dash + 1) : 0xFFFFFFFFu;
            if (port >= 0 && port < XBOX_MAX_CONTROLLERS)
                s_nfake++;
            if (!end) break;
            e = end + 1;
        }
    }
    if (s_debug)
        fprintf(stderr, "  [PAD] config: deadzone L=%d R=%d trigger=%d stick->dpad=%d "
                "map(a b x y lb rb lt rt)=%d %d %d %d %d %d %d %d fake=%d\n",
                s_dz_left, s_dz_right, s_trig_dz, s_stick_dpad,
                s_map[0], s_map[1], s_map[2], s_map[3], s_map[4], s_map[5],
                s_map[6], s_map[7], s_nfake);
}

/* Radial deadzone with rescale, so the stick still reaches full range. */
static void stick_deadzone(SHORT *px, SHORT *py, int dz)
{
    double x = *px, y = *py, m = sqrt(x * x + y * y), k, nx, ny;
    if (dz <= 0 || m == 0.0)
        return;
    if (m <= dz) {
        *px = *py = 0;
        return;
    }
    k = (m - dz) / (32767.0 - dz);
    if (k > 1.0) k = 1.0;
    nx = x / m * k * 32767.0;
    ny = y / m * k * 32767.0;
    if (nx > 32767.0) nx = 32767.0;
    if (nx < -32767.0) nx = -32767.0;
    if (ny > 32767.0) ny = 32767.0;
    if (ny < -32767.0) ny = -32767.0;
    *px = (SHORT)nx;
    *py = (SHORT)ny;
}

/* One XInput state -> one Xbox pad state (no keyboard). */
static void map_xinput(const XINPUT_STATE *xi, XBOX_INPUT_STATE *out)
{
    const XINPUT_GAMEPAD *g = &xi->Gamepad;
    unsigned src[8];
    int i;

    memset(out, 0, sizeof *out);
    out->dwPacketNumber = xi->dwPacketNumber;
    out->Gamepad.wButtons = g->wButtons & 0x00FF;   /* dpad, start, back, thumbs: same bits */

    src[0] = (g->wButtons & XINPUT_GAMEPAD_A) ? 255 : 0;
    src[1] = (g->wButtons & XINPUT_GAMEPAD_B) ? 255 : 0;
    src[2] = (g->wButtons & XINPUT_GAMEPAD_X) ? 255 : 0;
    src[3] = (g->wButtons & XINPUT_GAMEPAD_Y) ? 255 : 0;
    src[4] = (g->wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) ? 255 : 0;
    src[5] = (g->wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) ? 255 : 0;
    src[6] = g->bLeftTrigger  >= s_trig_dz ? g->bLeftTrigger  : 0;
    src[7] = g->bRightTrigger >= s_trig_dz ? g->bRightTrigger : 0;
    for (i = 0; i < 8; i++) {
        int d = s_map[i];
        if (d >= 0 && src[i] > out->Gamepad.bAnalogButtons[d])
            out->Gamepad.bAnalogButtons[d] = (BYTE)src[i];
    }

    out->Gamepad.sThumbLX = g->sThumbLX;
    out->Gamepad.sThumbLY = g->sThumbLY;
    out->Gamepad.sThumbRX = g->sThumbRX;
    out->Gamepad.sThumbRY = g->sThumbRY;
    stick_deadzone(&out->Gamepad.sThumbLX, &out->Gamepad.sThumbLY, s_dz_left);
    stick_deadzone(&out->Gamepad.sThumbRX, &out->Gamepad.sThumbRY, s_dz_right);

    if (s_stick_dpad) {
        if (out->Gamepad.sThumbLY >  16384) out->Gamepad.wButtons |= XBOX_GAMEPAD_DPAD_UP;
        if (out->Gamepad.sThumbLY < -16384) out->Gamepad.wButtons |= XBOX_GAMEPAD_DPAD_DOWN;
        if (out->Gamepad.sThumbLX < -16384) out->Gamepad.wButtons |= XBOX_GAMEPAD_DPAD_LEFT;
        if (out->Gamepad.sThumbLX >  16384) out->Gamepad.wButtons |= XBOX_GAMEPAD_DPAD_RIGHT;
    }
}

/* Is a fake (test) pad window open for this port? */
static int fake_active(DWORD port)
{
    static DWORD t0;
    DWORD now = GetTickCount(), t;
    int i;
    if (!s_nfake)
        return 0;
    if (!t0)
        t0 = now ? now : 1;
    t = now - t0;
    for (i = 0; i < s_nfake; i++)
        if ((DWORD)s_fake[i].port == port && t >= s_fake[i].from && t < s_fake[i].to)
            return 1;
    return 0;
}

/* XInputGetState on an empty slot is slow on some systems, and a hot-plugged
 * pad does not need millisecond latency to be noticed: an absent slot is
 * probed once a second, a present one on every call. */
static DWORD pad_query(DWORD port, XINPUT_STATE *st)
{
    static DWORD last_probe[XBOX_MAX_CONTROLLERS];
    static unsigned char probed[XBOX_MAX_CONTROLLERS];
    DWORD now = GetTickCount(), rc;

    cfg_load();
    {   /* tests: RECOMP_TEST_PAD=<file>, a host pad from "buttons lt rt lx ly rx ry", read again every 4 ms */
        static const char *f = (const char *)1; static DWORD at; static int v[7];
        if (f == (const char *)1) f = getenv("RECOMP_TEST_PAD");
        if (f && !port) {
            FILE *h;
            if (now - at >= 4 && (h = fopen(f, "r")) != NULL) { int n[7] = { 0 }; if (fscanf(h, "%i %i %i %i %i %i %i", n, n + 1, n + 2, n + 3, n + 4, n + 5, n + 6) == 7) memcpy(v, n, sizeof v); fclose(h); at = now; }
            memset(st, 0, sizeof *st);
            st->Gamepad.wButtons = (WORD)v[0]; st->Gamepad.bLeftTrigger = (BYTE)v[1]; st->Gamepad.bRightTrigger = (BYTE)v[2];
            st->Gamepad.sThumbLX = (SHORT)v[3]; st->Gamepad.sThumbLY = (SHORT)v[4]; st->Gamepad.sThumbRX = (SHORT)v[5]; st->Gamepad.sThumbRY = (SHORT)v[6];
            st->dwPacketNumber = ++g_last_packet[port]; g_controller_connected[port] = TRUE;
            return ERROR_SUCCESS;
        }
    }
    if (s_inject_on[port]) {
        *st = s_inject[port];
        return ERROR_SUCCESS;
    }
    if (fake_active(port)) {
        memset(st, 0, sizeof *st);
        st->dwPacketNumber = ++g_last_packet[port];
        if (!g_controller_connected[port]) {
            g_controller_connected[port] = TRUE;
            fprintf(stderr, "  [PAD] host pad %lu connected (simulated)\n", (unsigned long)port);
        }
        return ERROR_SUCCESS;
    }
    if (!g_controller_connected[port] && probed[port] && now - last_probe[port] < 1000)
        return ERROR_DEVICE_NOT_CONNECTED;
    rc = XInputGetState(port, st);
    if (rc == ERROR_SUCCESS) {
        if (!g_controller_connected[port]) {
            XINPUT_CAPABILITIES caps;
            g_controller_connected[port] = TRUE;
            if (XInputGetCapabilities(port, 0, &caps) == ERROR_SUCCESS)
                fprintf(stderr, "  [PAD] host pad %lu connected: XInput type %u subtype %u "
                        "(-> Xbox controller port %lu)\n", (unsigned long)port,
                        caps.Type, caps.SubType, (unsigned long)port + 1);
            else
                fprintf(stderr, "  [PAD] host pad %lu connected (-> Xbox controller port %lu)\n",
                        (unsigned long)port, (unsigned long)port + 1);
        }
    } else {
        if (g_controller_connected[port])
            fprintf(stderr, "  [PAD] host pad %lu disconnected\n", (unsigned long)port);
        g_controller_connected[port] = FALSE;
        last_probe[port] = now;
        probed[port] = 1;
    }
    return rc;
}

/* The host pad's own state, before mapping, deadzones or the keyboard: for
 * front ends that read controller buttons themselves (menus drawn over the
 * game). pState is an XINPUT_STATE. */
DWORD xbox_InputHostState(DWORD dwPort, void *pState)
{
    if (dwPort >= XBOX_MAX_CONTROLLERS || !pState)
        return ERROR_DEVICE_NOT_CONNECTED;
    return XInputGetState(dwPort, (XINPUT_STATE *)pState);
}

int xbox_InputHostType(DWORD dwPort)
{
    if (dwPort >= XBOX_MAX_CONTROLLERS)
        return XBOX_PAD_NONE;
#if defined(XBOX_INPUT_SDL3)
    return sdl3pad_get_type(dwPort) & 15;
#else
    {
        XINPUT_STATE st;
        return XInputGetState(dwPort, &st) == ERROR_SUCCESS ? XBOX_PAD_XBOX : XBOX_PAD_NONE;
    }
#endif
}

int xbox_InputHostModel(DWORD dwPort)
{
#if defined(XBOX_INPUT_SDL3)
    return dwPort < XBOX_MAX_CONTROLLERS ? sdl3pad_get_type(dwPort) >> 4 & 1 : 0;
#else
    (void)dwPort;
    return 0;
#endif
}

int xbox_InputHostTouch(DWORD dwPort)
{
#if defined(XBOX_INPUT_SDL3)
    return dwPort < XBOX_MAX_CONTROLLERS ? sdl3pad_get_type(dwPort) >> 5 & 1 : 0;
#else
    (void)dwPort;
    return 0;
#endif
}

void xbox_InputSetFaceSwap(int bits)
{
#if defined(XBOX_INPUT_SDL3)
    sdl3pad_set_swap(bits);
#else
    (void)bits;
#endif
}

BOOL xbox_InputPadPresent(DWORD dwPort)
{
    XINPUT_STATE st;
    if (dwPort >= XBOX_MAX_CONTROLLERS)
        return FALSE;
    return pad_query(dwPort, &st) == ERROR_SUCCESS;
}

/* The keyboard on port 0 (RECOMP_KEYBOARD=1) comes from keyboard.c, shared
 * with the SDL backend; the GDI window in fb_present.c records the keys. */

void xbox_InputInit(void)
{
    cfg_load();
}

DWORD xbox_InputGetState(DWORD dwPort, XBOX_INPUT_STATE *pState)
{
    XINPUT_STATE xi_state;
    DWORD result;

    if (dwPort >= XBOX_MAX_CONTROLLERS || !pState)
        return ERROR_DEVICE_NOT_CONNECTED;

    result = pad_query(dwPort, &xi_state);
    if (result != ERROR_SUCCESS) {
        if (dwPort == 0) {
            /* Keyboard and mouse stand in for an absent pad, so the game is
             * playable with no controller plugged in. */
            int kb;
            memset(pState, 0, sizeof *pState);
            kb = xbox_InputKeyboardPoll(pState);
            if (mkb_merge(dwPort, pState))
                g_controller_connected[dwPort] = TRUE;
            if (kb || mkb_enabled()) {
                if (xbox_input_filter) xbox_input_filter(dwPort, pState);
                return ERROR_SUCCESS;
            }
        }
        return result;
    }

    map_xinput(&xi_state, pState);
    xbox_InputDpadWalks(pState);

    if (dwPort == 0)
        keyboard_merge(pState);

    /* Mouse+keyboard merges on top of a real pad too: the mouse owns the
     * aim stick while it is moving, WASD owns movement while held. */
    if (dwPort == 0)
        mkb_merge(dwPort, pState);

    if (xbox_input_filter) xbox_input_filter(dwPort, pState);
    return ERROR_SUCCESS;
}

/* Strong rumble: both motors run at the stronger of the two levels. A title
 * written for the Duke drives mostly its big motor (MvC2 sends 65535 / 257 on
 * a heavy hit), which a modern pad's smaller motors or a DualSense's
 * actuators render as a faint buzz. Off by default; the title's host program
 * switches it (xbox_InputSetRumbleStrong). */
static volatile LONG s_rumble_strong;

void xbox_InputSetRumbleStrong(int on)
{
    InterlockedExchange(&s_rumble_strong, on ? 1 : 0);
}

/* Shortest rumble pulse in ms (sdl3_pad.c says why). SDL3 builds only; the
 * XInput path has no timer to end a held pulse. */
void xbox_InputSetRumbleMinMs(int ms)
{
#if defined(XBOX_INPUT_SDL3)
    sdl3pad_set_rumble_min_ms(ms);
#else
    (void)ms;
#endif
}

DWORD xbox_InputSetState(DWORD dwPort, const XBOX_VIBRATION *pVibration)
{
    XINPUT_VIBRATION xi_vib;

    if (dwPort >= XBOX_MAX_CONTROLLERS || !pVibration)
        return ERROR_DEVICE_NOT_CONNECTED;
    if (!g_controller_connected[dwPort])
        return ERROR_DEVICE_NOT_CONNECTED;

    xi_vib.wLeftMotorSpeed = pVibration->wLeftMotorSpeed;
    xi_vib.wRightMotorSpeed = pVibration->wRightMotorSpeed;
    if (s_rumble_strong) {
        WORD m = xi_vib.wLeftMotorSpeed > xi_vib.wRightMotorSpeed
               ? xi_vib.wLeftMotorSpeed : xi_vib.wRightMotorSpeed;
        xi_vib.wLeftMotorSpeed = xi_vib.wRightMotorSpeed = m;
    }
    return XInputSetState(dwPort, &xi_vib);
}

BOOL xbox_InputIsConnected(DWORD dwPort)
{
    if (dwPort >= XBOX_MAX_CONTROLLERS) return FALSE;
    return g_controller_connected[dwPort];
}

DWORD xbox_InputGetCapabilities(DWORD dwPort, DWORD dwFlags, XBOX_INPUT_CAPABILITIES *pCaps)
{
    XINPUT_CAPABILITIES xi_caps;
    DWORD result;

    if (dwPort >= XBOX_MAX_CONTROLLERS || !pCaps)
        return ERROR_DEVICE_NOT_CONNECTED;

    result = XInputGetCapabilities(dwPort, dwFlags, &xi_caps);
    if (result != ERROR_SUCCESS) return result;

    memset(pCaps, 0, sizeof(XBOX_INPUT_CAPABILITIES));
    pCaps->Type = xi_caps.Type;
    pCaps->SubType = xi_caps.SubType;
    pCaps->Flags = xi_caps.Flags;
    return ERROR_SUCCESS;
}

/* ---- Self-test: synthetic XInput states through the real path ------------
 * Drives usb_gamepad_report(), so what is checked is the 20-byte report the
 * game's USB stack would read, not just the mapper. */
extern int usb_gamepad_report(int pad, uint8_t *out, int max);

static int st_check(const char *name, int pad, const uint8_t *want, const uint8_t *got)
{
    int i, ok = memcmp(want, got, 20) == 0;
    fprintf(stderr, "  [PADTEST] %-28s pad %d %s  report=", name, pad, ok ? "PASS" : "FAIL");
    for (i = 0; i < 20; i++)
        fprintf(stderr, "%02X%s", got[i], i == 3 || i == 11 ? "|" : " ");
    if (!ok) {
        fprintf(stderr, " expected=");
        for (i = 0; i < 20; i++)
            fprintf(stderr, "%02X ", want[i]);
    }
    fputc('\n', stderr);
    return ok;
}

int xbox_InputSelfTest(void)
{
    int fails = 0, saved_dz_l, saved_dz_r, saved_sd, saved_kbd_dummy = 0, p;
    uint8_t got[20], want[20];
    XINPUT_STATE x;
    signed char saved_map[8];

    (void)saved_kbd_dummy;
    cfg_load();
    saved_dz_l = s_dz_left; saved_dz_r = s_dz_right; saved_sd = s_stick_dpad;
    memcpy(saved_map, s_map, sizeof saved_map);
    { static const signed char dflt[8] = { 0, 1, 2, 3, 4, 5, 6, 7 }; memcpy(s_map, dflt, 8); }
    s_dz_left = s_dz_right = 0; s_stick_dpad = 0;
    fprintf(stderr, "  [PADTEST] begin (default layout, deadzone off, stick->dpad off)\n");

    /* 1: face buttons -> analog A B X Y, shoulders -> Black/White */
    memset(&x, 0, sizeof x); x.dwPacketNumber = 1;
    x.Gamepad.wButtons = XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_Y |
                         XINPUT_GAMEPAD_LEFT_SHOULDER;
    memset(want, 0, 20); want[1] = 20;
    want[4] = 255; want[7] = 255; want[8] = 255;     /* A, Y, Black */
    s_inject[0] = x; s_inject_on[0] = 1;
    usb_gamepad_report(0, got, 20);
    fails += !st_check("A+Y+LB -> A,Y,Black", 0, want, got);

    /* 2: digital group: dpad, start, back, thumb clicks; RB -> White; B, X */
    x.Gamepad.wButtons = XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_RIGHT |
                         XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_BACK |
                         XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB |
                         XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_B |
                         XINPUT_GAMEPAD_X;
    memset(want, 0, 20); want[1] = 20;
    want[2] = 0x01 | 0x08 | 0x10 | 0x20 | 0x40 | 0x80;
    want[5] = 255; want[6] = 255; want[9] = 255;     /* B, X, White */
    s_inject[0] = x;
    usb_gamepad_report(0, got, 20);
    fails += !st_check("dpad/start/back/clicks/B/X/RB", 0, want, got);

    /* 3: triggers and sticks, exact pass-through with deadzone off */
    memset(&x, 0, sizeof x); x.dwPacketNumber = 3;
    x.Gamepad.bLeftTrigger = 200; x.Gamepad.bRightTrigger = 77;
    x.Gamepad.sThumbLX = 20000; x.Gamepad.sThumbLY = -10000;
    x.Gamepad.sThumbRX = -32768 + 1; x.Gamepad.sThumbRY = 1234;
    memset(want, 0, 20); want[1] = 20;
    want[10] = 200; want[11] = 77;
    want[12] = 20000 & 255; want[13] = 20000 >> 8;
    want[14] = (uint8_t)(-10000 & 255); want[15] = (uint8_t)((-10000 >> 8) & 255);
    want[16] = (uint8_t)((-32767) & 255); want[17] = (uint8_t)(((-32767) >> 8) & 255);
    want[18] = 1234 & 255; want[19] = 1234 >> 8;
    s_inject[0] = x;
    usb_gamepad_report(0, got, 20);
    fails += !st_check("triggers + sticks exact", 0, want, got);

    /* 4: deadzone on: small deflection -> 0, full stays full; stick->dpad */
    s_dz_left = 7849; s_dz_right = 8689; s_stick_dpad = 1;
    memset(&x, 0, sizeof x); x.dwPacketNumber = 4;
    x.Gamepad.sThumbLX = 5000; x.Gamepad.sThumbLY = 5000;     /* inside */
    x.Gamepad.sThumbRX = 32767;                               /* full */
    x.Gamepad.bLeftTrigger = 20;                              /* under 30 */
    memset(want, 0, 20); want[1] = 20;
    want[16] = 0xFF; want[17] = 0x7F;
    s_inject[0] = x;
    usb_gamepad_report(0, got, 20);
    fails += !st_check("deadzone small->0, full->full", 0, want, got);

    memset(&x, 0, sizeof x); x.dwPacketNumber = 5;
    x.Gamepad.sThumbLX = -32767;                              /* full left */
    memset(want, 0, 20); want[1] = 20;
    want[2] = 0x04;                                           /* stick -> dpad left */
    want[12] = 0x01; want[13] = 0x80;                         /* -32767 */
    s_inject[0] = x;
    usb_gamepad_report(0, got, 20);
    fails += !st_check("stick left -> dpad + axis", 0, want, got);

    /* 5: remap lb<->rb and 4 players: each pad reports only its own state */
    s_dz_left = s_dz_right = 0; s_stick_dpad = 0;
    s_inject_on[0] = 0;
    for (p = 0; p < 4; p++) {
        memset(&x, 0, sizeof x); x.dwPacketNumber = 10 + p;
        x.Gamepad.wButtons = (WORD)(p == 0 ? XINPUT_GAMEPAD_A : p == 1 ? XINPUT_GAMEPAD_B :
                                    p == 2 ? XINPUT_GAMEPAD_X : XINPUT_GAMEPAD_Y);
        s_inject[p] = x; s_inject_on[p] = 1;
    }
    for (p = 0; p < 4; p++) {
        memset(want, 0, 20); want[1] = 20; want[4 + p] = 255;
        usb_gamepad_report(p, got, 20);
        fails += !st_check("4 pads, own buttons only", p, want, got);
    }
    s_map[4] = 5; s_map[5] = 4;                               /* swap LB/RB */
    memset(&x, 0, sizeof x); x.dwPacketNumber = 20;
    x.Gamepad.wButtons = XINPUT_GAMEPAD_LEFT_SHOULDER;
    s_inject[1] = x;
    memset(want, 0, 20); want[1] = 20; want[9] = 255;         /* LB -> White */
    usb_gamepad_report(1, got, 20);
    fails += !st_check("remap LB=white", 1, want, got);

    for (p = 0; p < 4; p++) s_inject_on[p] = 0;
    s_dz_left = saved_dz_l; s_dz_right = saved_dz_r; s_stick_dpad = saved_sd;
    memcpy(s_map, saved_map, sizeof saved_map);
    fprintf(stderr, "  [PADTEST] done: %s (%d failing)\n", fails ? "FAIL" : "ALL PASS", fails);
    fflush(stderr);
    return fails;
}

/* ======================================================================== */
#else /* POSIX with SDL2 */
/* ====================  SDL2 GameController backend  ===================== */
/* ======================================================================== */

#include <SDL.h>

static SDL_GameController *g_pads[XBOX_MAX_CONTROLLERS];
static BOOL  g_controller_connected[XBOX_MAX_CONTROLLERS];
static DWORD g_packet[XBOX_MAX_CONTROLLERS];

/* Set while the framebuffer window's main thread pumps SDL events
 * (src/video/fb_present_sdl.c). The pump already updates the controllers,
 * and SDL_GameControllerUpdate pumps events itself, which on macOS must only
 * happen on the main thread; so then this side only reads them. */
static volatile int g_main_pump;

void xbox_InputSetMainPump(int on)
{
    g_main_pump = on;
}

/* Whether any controller is open: SDL must stay up for it at shutdown. */
int xbox_InputAnyOpen(void)
{
    for (int i = 0; i < XBOX_MAX_CONTROLLERS; i++)
        if (g_pads[i])
            return 1;
    return 0;
}

/* Open up to XBOX_MAX_CONTROLLERS attached game controllers. */
static void open_controllers(void)
{
    int slot = 0;
    for (int i = 0; i < SDL_NumJoysticks() && slot < XBOX_MAX_CONTROLLERS; i++) {
        if (!SDL_IsGameController(i))
            continue;
        if (!g_pads[slot]) {
            g_pads[slot] = SDL_GameControllerOpen(i);
            g_controller_connected[slot] = (g_pads[slot] != NULL);
        }
        slot++;
    }
}

void xbox_InputInit(void)
{
    /* Keep the default SIGINT/SIGTERM: SDL would turn them into an SDL_QUIT
     * that nothing reads without a window, and Ctrl-C would stop working. */
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER))
        SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
    open_controllers();
}

DWORD xbox_InputGetState(DWORD dwPort, XBOX_INPUT_STATE *pState)
{
    if (dwPort >= XBOX_MAX_CONTROLLERS || !pState)
        return ERROR_DEVICE_NOT_CONNECTED;

    SDL_GameController *c = g_pads[dwPort];
    if (!c || !SDL_GameControllerGetAttached(c)) {
        g_controller_connected[dwPort] = FALSE;
        if (dwPort == 0 && xbox_InputKeyboardPoll(pState))
            return ERROR_SUCCESS;
        return ERROR_DEVICE_NOT_CONNECTED;
    }

    if (!g_main_pump)
        SDL_GameControllerUpdate();
    g_controller_connected[dwPort] = TRUE;

    memset(pState, 0, sizeof(XBOX_INPUT_STATE));
    pState->dwPacketNumber = ++g_packet[dwPort];

    WORD btn = 0;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_UP))    btn |= XBOX_GAMEPAD_DPAD_UP;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_DOWN))  btn |= XBOX_GAMEPAD_DPAD_DOWN;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_LEFT))  btn |= XBOX_GAMEPAD_DPAD_LEFT;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) btn |= XBOX_GAMEPAD_DPAD_RIGHT;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_START))      btn |= XBOX_GAMEPAD_START;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_BACK))       btn |= XBOX_GAMEPAD_BACK;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_LEFTSTICK))  btn |= XBOX_GAMEPAD_LEFT_THUMB;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_RIGHTSTICK)) btn |= XBOX_GAMEPAD_RIGHT_THUMB;
    pState->Gamepad.wButtons = btn;

    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_A] =
        SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_A) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_B] =
        SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_B) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_X] =
        SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_X) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_Y] =
        SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_Y) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_BLACK] =
        SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_LEFTSHOULDER) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_WHITE] =
        SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) ? 255 : 0;

    /* SDL trigger axes are 0..32767 -> Xbox analog button 0..255 */
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_LTRIGGER] =
        (BYTE)(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT) >> 7);
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_RTRIGGER] =
        (BYTE)(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) >> 7);

    /* SDL Y axis points down; the Xbox Y axis points up -- invert.
     * Use (-1 - v) so v = -32768 does not overflow SHORT. */
    pState->Gamepad.sThumbLX = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX);
    pState->Gamepad.sThumbLY =
        (SHORT)(-1 - SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY));
    pState->Gamepad.sThumbRX = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTX);
    pState->Gamepad.sThumbRY =
        (SHORT)(-1 - SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTY));

    if (dwPort == 0)
        keyboard_merge(pState);
    return ERROR_SUCCESS;
}

DWORD xbox_InputSetState(DWORD dwPort, const XBOX_VIBRATION *pVibration)
{
    if (dwPort >= XBOX_MAX_CONTROLLERS || !pVibration)
        return ERROR_DEVICE_NOT_CONNECTED;

    SDL_GameController *c = g_pads[dwPort];
    if (!c) return ERROR_DEVICE_NOT_CONNECTED;

    /* SDL rumble needs a duration; refresh for ~1s on each call (the game
     * polls vibration continuously). */
    SDL_GameControllerRumble(c, pVibration->wLeftMotorSpeed,
                             pVibration->wRightMotorSpeed, 1000);
    return ERROR_SUCCESS;
}

BOOL xbox_InputPadPresent(DWORD dwPort)
{
    return dwPort < XBOX_MAX_CONTROLLERS && g_pads[dwPort] != NULL;
}

int xbox_InputSelfTest(void) { return 0; }

BOOL xbox_InputIsConnected(DWORD dwPort)
{
    if (dwPort >= XBOX_MAX_CONTROLLERS) return FALSE;
    return g_controller_connected[dwPort];
}

DWORD xbox_InputGetCapabilities(DWORD dwPort, DWORD dwFlags, XBOX_INPUT_CAPABILITIES *pCaps)
{
    (void)dwFlags;
    if (dwPort >= XBOX_MAX_CONTROLLERS || !pCaps)
        return ERROR_DEVICE_NOT_CONNECTED;
    if (!g_pads[dwPort])
        return ERROR_DEVICE_NOT_CONNECTED;

    memset(pCaps, 0, sizeof(XBOX_INPUT_CAPABILITIES));
    pCaps->Type    = 1;   /* XINPUT_DEVTYPE_GAMEPAD */
    pCaps->SubType = 1;   /* XINPUT_DEVSUBTYPE_GAMEPAD */
    pCaps->Flags   = 0;
    return ERROR_SUCCESS;
}

#endif /* _WIN32 */
