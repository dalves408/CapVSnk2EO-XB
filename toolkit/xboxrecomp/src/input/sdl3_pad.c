/**
 * Host gamepads through SDL3 on Windows: see sdl3_pad.h.
 *
 * SDL is started on the first call, with only its gamepad subsystem (no
 * video, no audio, no window); the game window stays the toolkit's own.
 * Its gamepad and joystick events are switched off, so nothing queues up
 * unread: the state is read straight from the open pads after
 * SDL_UpdateGamepads, and the pad list is checked a few times a second for
 * pads plugged in or pulled out. Windows device messages are handled on
 * SDL's own joystick thread (SDL_HINT_JOYSTICK_THREAD, on by default), so
 * the callers can be any threads; one lock keeps them out of each other.
 *
 * Pads read in the background like XInput did, so a pad keeps working when
 * another window has the focus, unless the title sets sdl3pad_set_focus_check.
 */
#include "sdl3_pad.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#define NPADS 4
#ifndef MemoryBarrier
#define MemoryBarrier() __sync_synchronize()
#endif

static SRWLOCK        s_lock = SRWLOCK_INIT;
static int            s_state;          /* 0 not started, 1 running, -1 failed */
static SDL_Gamepad   *s_pad[NPADS];
static DWORD          s_packet[NPADS];
static XINPUT_GAMEPAD s_last[NPADS];
static Uint64         s_last_update, s_last_scan;

static SdlPadShare   *s_remote;
static int            s_touch;
static XINPUT_GAMEPAD s_tg;
static DWORD          s_tpacket;
static Uint64         s_used;
static volatile LONG  s_min_ms;

static void start_locked(void)
{
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "  [PAD] SDL3 gamepad start failed: %s -- no controllers\n", SDL_GetError());
        s_state = -1;
        return;
    }
    SDL_SetGamepadEventsEnabled(false);
    SDL_SetJoystickEventsEnabled(false);
    {
        int v = SDL_GetVersion();
        fprintf(stderr, "  [PAD] SDL %d.%d.%d gamepad input\n",
                SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v));
    }
    s_state = 1;
}

static int slot_of(SDL_JoystickID id)
{
    int i;
    for (i = 0; i < NPADS; i++)
        if (s_pad[i] && SDL_GetGamepadID(s_pad[i]) == id)
            return i;
    return -1;
}

/* Close pads that went away, move the rest down to the lowest ports, open new ones into the lowest free ports.
 *
 * The moving matters because the title's first controller port is always plugged in (the keyboard is player 1) and
 * only ports 2-4 follow the host pads (ohci.c). Left where they were, the pads after an unplugged one keep their
 * ports: pull out pad 1 of two and the other stays player 2, so the title still sees two players with one pad in
 * hand. Moved down, it becomes player 1 and port 2 empties, which the title sees as that controller removed. */
static void scan_locked(void)
{
    SDL_JoystickID *ids;
    int i, j, n = 0, gone = 0;

    for (i = 0; i < NPADS; i++)
        if (s_pad[i] && !SDL_GamepadConnected(s_pad[i])) {
            fprintf(stderr, "  [PAD] host pad %d disconnected\n", i);
            SDL_CloseGamepad(s_pad[i]);
            s_pad[i] = NULL;
            gone = 1;
        }
    for (i = 0; gone && i < NPADS; i++) {
        if (s_pad[i])
            continue;
        for (j = i + 1; j < NPADS && !s_pad[j]; j++)
            ;
        if (j == NPADS)
            break;
        s_pad[i] = s_pad[j];
        s_last[i] = s_last[j];
        s_packet[i] = s_packet[j] + 1;          /* a new number: the state may differ from what port i had */
        s_pad[j] = NULL;
        memset(&s_last[j], 0, sizeof s_last[j]);
        SDL_SetGamepadPlayerIndex(s_pad[i], i);
        fprintf(stderr, "  [PAD] host pad %d moved to Xbox controller port %d (a lower port was unplugged)\n",
                j, i + 1);
    }

    ids = SDL_GetGamepads(&n);
    for (i = 0; ids && i < n; i++) {
        int slot;
        SDL_Gamepad *gp;
        if (slot_of(ids[i]) >= 0)
            continue;
        for (slot = 0; slot < NPADS && s_pad[slot]; slot++)
            ;
        if (slot == NPADS)
            break;
        gp = SDL_OpenGamepad(ids[i]);
        if (!gp)
            continue;
        s_pad[slot] = gp;
        memset(&s_last[slot], 0, sizeof s_last[slot]);
        SDL_SetGamepadPlayerIndex(gp, slot);     /* player lights on pads that have them */
        fprintf(stderr, "  [PAD] host pad %d connected: %s (%s, SDL) -> Xbox controller port %d\n",
                slot, SDL_GetGamepadName(gp) ? SDL_GetGamepadName(gp) : "?",
                SDL_GetGamepadStringForType(SDL_GetGamepadType(gp)) ?
                    SDL_GetGamepadStringForType(SDL_GetGamepadType(gp)) : "unknown", slot + 1);
        fprintf(stderr, "  [PAD] host pad %d rumble: %s\n", slot,
                SDL_GetBooleanProperty(SDL_GetGamepadProperties(gp), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false)
                    ? "yes" : "not reported by the pad");
    }
    SDL_free(ids);
    /* Gamepad and joystick events are off; drop anything else SDL queued. */
#if defined(_WIN32)      /* elsewhere the title's window reads the same queue */
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
#endif
}

/* Fresh pad state at most every half millisecond, the pad list every 250 ms. */
static int ready_locked(void)
{
    Uint64 now;
    if (!s_state)
        start_locked();
    if (s_state < 0)
        return 0;
    now = SDL_GetTicksNS();
    if (now - s_last_update >= 500000 || !s_last_update) {
        SDL_UpdateGamepads();
        s_last_update = now;
    }
    if (now - s_last_scan >= 250000000 || !s_last_scan) {
        scan_locked();
        s_last_scan = now;
    }
    return 1;
}

/* A Retroid handheld's own buttons: its "Controller style" is Retro (their letters as on a Super Nintendo pad), and not
 * Xbox. The system says which in persist.sys.gamepad.type: 0 Retro, 1 Xbox, 2 the pad is off. */
#if defined(__ANDROID__)
#include <sys/system_properties.h>
static int retro_style(SDL_Gamepad *g)
{
    static Uint64 at;
    static int is;
    char v[PROP_VALUE_MAX] = "";
    if (SDL_GetGamepadVendor(g) != 0x2022) return 0;
    if (!at || SDL_GetTicks() - at > 500) {             /* it can be changed while the game runs */
        is = __system_property_get("persist.sys.gamepad.type", v) > 0 && v[0] == '0';
        at = SDL_GetTicks() + 1;
    }
    return is;
}
#else
#define retro_style(g) 0
#endif

int sdl3pad_get_type(DWORD port)
{
    int t = 0;
    if (port >= NPADS)
        return 0;
    if (s_remote)
        return (int)s_remote->pad[port].type;
    AcquireSRWLockExclusive(&s_lock);
    if (ready_locked() && s_pad[port]) {
        switch (SDL_GetGamepadType(s_pad[port])) {
        case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4:  t = 2; break;   /* XBOX_PAD_PS4 */
        case SDL_GAMEPAD_TYPE_PS5:                              t = 3; break;   /* XBOX_PAD_PS5 */
        case SDL_GAMEPAD_TYPE_XBOX360:                          t = (retro_style(s_pad[port]) ? 5 : 1) | 16; break;   /* bit 4: the older kind (xbox_InputHostModel) */
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:                  t = 4 | 16; break;       /* and Joy-Cons */
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_GAMEPAD_TYPE_GAMECUBE:                         t = 4; break;   /* XBOX_PAD_NINTENDO */
        default:                                                t = retro_style(s_pad[port]) ? 5 : 1; break;   /* XBOX_PAD_XBOX: Xbox, and the rest */
        }
    } else if (!port && s_touch)
        t = 1;
    if (!port && s_touch) t |= 32;                      /* the controls on the screen are in use (xbox_InputHostTouch) */
    ReleaseSRWLockExclusive(&s_lock);
    return t;
}

static volatile LONG s_swap;
void sdl3pad_set_swap(int bits)
{
    InterlockedExchange(&s_swap, bits & 3);
    if (s_remote) s_remote->swap = 4u | (uint32_t)(bits & 3);
}

static int (*volatile s_focus)(void);
void sdl3pad_set_focus_check(int (*in_front)(void)) { s_focus = in_front; }

static SHORT flip_y(Sint16 v)
{
    return v == -32768 ? 32767 : (SHORT)-v;     /* SDL's Y points down, XInput's up */
}

static BYTE trigger(Sint16 v)
{
    return v <= 0 ? 0 : (BYTE)((v * 255 + 16383) / 32767);
}

DWORD sdl3pad_get_state(DWORD port, XINPUT_STATE *st)
{
    SDL_Gamepad *g;
    XINPUT_GAMEPAD x;
    DWORD rc = ERROR_DEVICE_NOT_CONNECTED;

    if (port >= NPADS || !st)
        return ERROR_BAD_ARGUMENTS;
    if (s_remote) {
        int i;
        for (i = 0; i < 1000; i++) {
            uint32_t q = s_remote->seq, t;
            if (q & 1) continue;
            MemoryBarrier();
            t = s_remote->pad[port].type; *st = s_remote->pad[port].st;
            MemoryBarrier();
            if (s_remote->seq == q) return t ? ERROR_SUCCESS : ERROR_DEVICE_NOT_CONNECTED;
        }
        return ERROR_DEVICE_NOT_CONNECTED;
    }
    AcquireSRWLockExclusive(&s_lock);
    if (ready_locked() && (g = s_pad[port]) != NULL) {
        WORD b = 0;
        memset(&x, 0, sizeof x);
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_UP))        b |= XINPUT_GAMEPAD_DPAD_UP;
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_DOWN))      b |= XINPUT_GAMEPAD_DPAD_DOWN;
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_LEFT))      b |= XINPUT_GAMEPAD_DPAD_LEFT;
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_RIGHT))     b |= XINPUT_GAMEPAD_DPAD_RIGHT;
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_START))          b |= XINPUT_GAMEPAD_START;
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_BACK))           b |= XINPUT_GAMEPAD_BACK;
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_LEFT_STICK))     b |= XINPUT_GAMEPAD_LEFT_THUMB;
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_RIGHT_STICK))    b |= XINPUT_GAMEPAD_RIGHT_THUMB;
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER))  b |= XINPUT_GAMEPAD_LEFT_SHOULDER;
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) b |= XINPUT_GAMEPAD_RIGHT_SHOULDER;
        /* By position: bottom A, right B, left X, top Y (Xbox layout). */
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_SOUTH))          b |= XINPUT_GAMEPAD_A;
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_EAST))           b |= XINPUT_GAMEPAD_B;
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_WEST))           b |= XINPUT_GAMEPAD_X;
        if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_NORTH))          b |= XINPUT_GAMEPAD_Y;
        /* Guide, touchpad, misc and paddles are left out on purpose. */
        if ((s_swap & 1) && ((b & XINPUT_GAMEPAD_A) != 0) != ((b & XINPUT_GAMEPAD_B) != 0))
            b ^= XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B;           /* the title's choice: A and B the other way */
        if ((s_swap & 2) && ((b & XINPUT_GAMEPAD_X) != 0) != ((b & XINPUT_GAMEPAD_Y) != 0))
            b ^= XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y;
        x.wButtons = b;
        x.bLeftTrigger  = trigger(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
        x.bRightTrigger = trigger(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
        x.sThumbLX = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX);
        x.sThumbLY = flip_y(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY));
        x.sThumbRX = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTX);
        x.sThumbRY = flip_y(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTY));
        if (s_focus && !s_focus())
            memset(&x, 0, sizeof x);                      /* another window has it: nothing held */
        if (memcmp(&x, &s_last[port], sizeof x) != 0) {   /* XInput's rule: new number on change */
            s_last[port] = x;
            s_packet[port]++;
            s_used = SDL_GetTicks();
        }
        st->dwPacketNumber = s_packet[port];
        st->Gamepad = x;
        rc = ERROR_SUCCESS;
        if (!port && s_touch) {
            st->Gamepad.wButtons |= s_tg.wButtons;
            if (s_tg.bLeftTrigger) st->Gamepad.bLeftTrigger = s_tg.bLeftTrigger;
            if (s_tg.bRightTrigger) st->Gamepad.bRightTrigger = s_tg.bRightTrigger;
            if (s_tg.sThumbLX || s_tg.sThumbLY) { st->Gamepad.sThumbLX = s_tg.sThumbLX; st->Gamepad.sThumbLY = s_tg.sThumbLY; }
            if (s_tg.sThumbRX || s_tg.sThumbRY) { st->Gamepad.sThumbRX = s_tg.sThumbRX; st->Gamepad.sThumbRY = s_tg.sThumbRY; }
            st->dwPacketNumber += s_tpacket;
        }
    } else if (!port && s_touch) {
        st->Gamepad = s_tg;
        st->dwPacketNumber = s_tpacket;
        rc = ERROR_SUCCESS;
    }
    ReleaseSRWLockExclusive(&s_lock);
    return rc;
}

/* Shortest rumble, in ms (sdl3pad_set_rumble_min_ms; 0 = as the title sends
 * it). A title that pulses its motors for a frame or two -- MvC2 starts a
 * hit's rumble and stops it one report later, NHL Hitz a few frames later --
 * ends before a modern pad's motor has spun up, so the hit is not felt. A
 * stop that comes sooner than this after the start becomes a timed rumble at
 * the level that was playing, which SDL ends by itself. */
static Uint64        s_on_at[NPADS];
static Uint16        s_on_lo[NPADS], s_on_hi[NPADS];

void sdl3pad_set_rumble_min_ms(int ms)
{
    InterlockedExchange(&s_min_ms, ms > 0 ? ms : 0);
}

DWORD sdl3pad_set_state(DWORD port, XINPUT_VIBRATION *vib)
{
    DWORD rc = ERROR_DEVICE_NOT_CONNECTED;
    if (port >= NPADS || !vib)
        return ERROR_BAD_ARGUMENTS;
    if (s_remote) {
        s_remote->min_ms = (uint32_t)s_min_ms;
        s_remote->vib[port] = (uint32_t)vib->wLeftMotorSpeed | (uint32_t)vib->wRightMotorSpeed << 16;
        MemoryBarrier();
        s_remote->vib_n[port]++;
        return s_remote->pad[port].type ? ERROR_SUCCESS : ERROR_DEVICE_NOT_CONNECTED;
    }
    AcquireSRWLockExclusive(&s_lock);
    /* XInput holds a level until told otherwise; SDL wants a time. The game
     * sends a new level whenever it changes, so a long one is the same. */
    if (ready_locked() && s_pad[port]) {
        Uint16 lo = vib->wLeftMotorSpeed, hi = vib->wRightMotorSpeed;
        Uint32 ms = 60000;
        Uint64 now = SDL_GetTicks();
        LONG min_ms = s_min_ms;
        if (lo || hi) {
            s_on_at[port] = now ? now : 1;
            s_on_lo[port] = lo;
            s_on_hi[port] = hi;
        } else if (s_on_at[port] && min_ms && now - s_on_at[port] < (Uint64)min_ms) {
            ms = (Uint32)(min_ms - (LONG)(now - s_on_at[port]));
            lo = s_on_lo[port];
            hi = s_on_hi[port];
            s_on_at[port] = 0;
        } else {
            s_on_at[port] = 0;
        }
        {
            /* For a report of no rumble: whether the title sends any, and whether the pad takes it. The first few
             * starts of each pad, every failure, and a count every 100 starts. */
            static unsigned starts[NPADS], fails[NPADS];
            bool ok = SDL_RumbleGamepad(s_pad[port], lo, hi, ms);
            if (vib->wLeftMotorSpeed || vib->wRightMotorSpeed) {
                starts[port]++;
                if (starts[port] <= 3 || starts[port] % 100 == 0)
                    fprintf(stderr, "  [RUMBLE] pad %lu: rumble #%u, motors %u/%u (sent %u/%u for %u ms)%s%s\n",
                            (unsigned long)port, starts[port], vib->wLeftMotorSpeed, vib->wRightMotorSpeed, lo, hi,
                            (unsigned)ms, ok ? "" : ", FAILED: ", ok ? "" : SDL_GetError());
            }
            if (!ok && ++fails[port] <= 3)
                fprintf(stderr, "  [RUMBLE] pad %lu: SDL refused rumble: %s\n", (unsigned long)port, SDL_GetError());
        }
        rc = ERROR_SUCCESS;
    }
    ReleaseSRWLockExclusive(&s_lock);
    return rc;
}

DWORD sdl3pad_get_caps(DWORD port, DWORD flags, XINPUT_CAPABILITIES *caps)
{
    DWORD rc = ERROR_DEVICE_NOT_CONNECTED;
    (void)flags;
    if (port >= NPADS || !caps)
        return ERROR_BAD_ARGUMENTS;
    if (s_remote || (!port && s_touch && !s_pad[0])) {
        memset(caps, 0, sizeof *caps);
        caps->Type = XINPUT_DEVTYPE_GAMEPAD;
        caps->SubType = XINPUT_DEVSUBTYPE_GAMEPAD;
        if (s_remote && s_remote->pad[port].rumbles) caps->Vibration.wLeftMotorSpeed = caps->Vibration.wRightMotorSpeed = 0xFFFF;
        return !s_remote || s_remote->pad[port].type ? ERROR_SUCCESS : ERROR_DEVICE_NOT_CONNECTED;
    }
    AcquireSRWLockExclusive(&s_lock);
    if (ready_locked() && s_pad[port]) {
        memset(caps, 0, sizeof *caps);
        caps->Type = XINPUT_DEVTYPE_GAMEPAD;
        caps->SubType = XINPUT_DEVSUBTYPE_GAMEPAD;
        caps->Vibration.wLeftMotorSpeed = caps->Vibration.wRightMotorSpeed =
            (SDL_GetBooleanProperty(SDL_GetGamepadProperties(s_pad[port]),
                                    SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false)) ? 0xFFFF : 0;
        rc = ERROR_SUCCESS;
    }
    ReleaseSRWLockExclusive(&s_lock);
    return rc;
}

void sdl3pad_use_remote(SdlPadShare *s) { s_remote = s; }

void sdl3pad_publish(SdlPadShare *s)
{
    static SdlPadShare *was;
    static uint32_t had[NPADS], type[NPADS], rumbles[NPADS], pass;
    static uint8_t there[NPADS];
    SdlPadShare n;
    int i;
    pass++;
    if (s != was) { was = s; memset(had, 0, sizeof had); }
    if (s->swap & 4u && (s->swap & 3u) != (uint32_t)s_swap) sdl3pad_set_swap((int)(s->swap & 3u));
    memset(&n, 0, sizeof n);
    for (i = 0; i < NPADS; i++) {
        XINPUT_CAPABILITIES c;
        /* This runs hundreds of times a second: a port without a pad is looked at every 16th time, and what kind of
         * pad it is, and whether it rumbles, every 64th. */
        if (!there[i] && (pass + (uint32_t)i) % 16) continue;
        if (sdl3pad_get_state((DWORD)i, &n.pad[i].st) != ERROR_SUCCESS) { there[i] = 0; continue; }
        if (!there[i] || (pass + (uint32_t)i) % 64 == 0) {
            type[i] = (uint32_t)sdl3pad_get_type((DWORD)i);
            rumbles[i] = sdl3pad_get_caps((DWORD)i, 0, &c) == ERROR_SUCCESS && c.Vibration.wLeftMotorSpeed != 0;
        }
        there[i] = 1;
        n.pad[i].type = type[i]; n.pad[i].rumbles = rumbles[i];
    }
    s->seq++;
    MemoryBarrier();
    memcpy(s->pad, n.pad, sizeof n.pad);
    MemoryBarrier();
    s->seq++;
    for (i = 0; i < NPADS; i++) if (s->vib_n[i] != had[i]) {
        XINPUT_VIBRATION v;
        had[i] = s->vib_n[i];
        v.wLeftMotorSpeed = (WORD)s->vib[i]; v.wRightMotorSpeed = (WORD)(s->vib[i] >> 16);
        sdl3pad_set_rumble_min_ms((int)s->min_ms);
        sdl3pad_set_state((DWORD)i, &v);
    }
}

void sdl3pad_set_touch(int on, const XINPUT_GAMEPAD *g)
{
    AcquireSRWLockExclusive(&s_lock);
    if (on && g) { if (memcmp(&s_tg, g, sizeof s_tg)) { s_tg = *g; s_tpacket++; } }
    else if (s_touch) { memset(&s_tg, 0, sizeof s_tg); s_tpacket++; }
    s_touch = on;
    ReleaseSRWLockExclusive(&s_lock);
}

uint64_t sdl3pad_last_used(int *n)
{
    int i, k = 0;
    for (i = 0; i < NPADS; i++) k += s_pad[i] != NULL;
    if (n) *n = k;
    return s_used;
}
