/* cvs2_settings.c - the player's settings, kept in <data>\settings.ini, and what puts them to work: the sound levels, the
 * game's Button Config, the keyboard's keys, rumble, and how the window opens. The F1 menu (cvs2_overlay.c) changes them.
 *
 * Music and effects apart, after the MvC2 port: the music is CRI ADX streams. A stream's tick sends the volume wanted
 * (stream + 0x9C, 0 to -999 in 0.1 dB, the game's own for each track) to its sound port when it differs from the one sent
 * (+ 0xA0), through "setvol" (config/addresses.json). The player's level is added there, and a change marks each stream as
 * not sent. Every other voice of the sound chip is an effect or a voice and is scaled by the toolkit (apu_set_sfx_gain).
 *
 * Button Config: eight words for each controller at CVS2_SAVED + 0x20, the number of an action for each button (the
 * game's table of what they press is at 0x318EF8, USA): X, Y, right trigger or white, A, B, left trigger or black, Back, and
 * Back a second time, which adds to the first. Only fights in AC-ISM use it: EO-ISM has buttons of its own.
 * What the player chose is put back each time the game sets its settings up or loads them, and a change made in the
 * game's own screen is taken over when the game saves. */
#include <windows.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "input/keyboard.h"
#include "cvs2_settings.h"
#include "cvs2_region.h"

extern ptrdiff_t g_xbox_mem_offset;
#ifndef RECOMP_REGS_SLOT
extern __declspec(thread) uint32_t g_esp, g_esi;     /* the game's registers, one set per thread */
#endif
extern const char *cvs2_data_dir(void);
#define G8(a)  (*(volatile uint8_t  *)((uint8_t *)g_xbox_mem_offset + (uint32_t)(a)))
#define G16(a) (*(volatile uint16_t *)((uint8_t *)g_xbox_mem_offset + (uint32_t)(a)))
#define G32(a) (*(volatile uint32_t *)((uint8_t *)g_xbox_mem_offset + (uint32_t)(a)))

/* ---- settings.ini --------------------------------------------------------------------------------------------------- */
static const char *ini(void)
{
    static char p[MAX_PATH];                          /* a full path: Windows looks for a bare or relative one in its own folder */
    if (!p[0]) { char t[MAX_PATH]; snprintf(t, sizeof t, "%s\\settings.ini", cvs2_data_dir()); if (!GetFullPathNameA(t, sizeof p, p, NULL)) snprintf(p, sizeof p, "%s", t); }
    return p;
}
int  cvs2_ini_int(const char *sec, const char *key, int def) { return (int)GetPrivateProfileIntA(sec, key, def, ini()); }
void cvs2_ini_put(const char *sec, const char *key, int v) { char t[16]; snprintf(t, sizeof t, "%d", v); WritePrivateProfileStringA(sec, key, t, ini()); }
void cvs2_ini_str(const char *sec, const char *key, const char *def, char *out, size_t n) { GetPrivateProfileStringA(sec, key, def, out, (DWORD)n, ini()); }
void cvs2_ini_put_str(const char *sec, const char *key, const char *v) { WritePrivateProfileStringA(sec, key, v && *v ? v : NULL, ini()); }

/* ---- sound ---------------------------------------------------------------------------------------------------------- */
extern void apu_music_begin(void), apu_music_end(void), apu_set_sfx_gain(float g);
extern long apu_music_voice_offs(void);
extern size_t xbox_GetMappedSize(void);
static const char *const VOL_KEY[2] = { "music", "effects" };
static volatile LONG s_vol[2] = { 100, 100 };
static volatile uint32_t s_stream[8];

static int stream_ok(uint32_t o) { return o >= 0x10000u && o + 0x100u < xbox_GetMappedSize(); }
static void music_again(void)
{
    for (int i = 0; i < 8; i++) if (s_stream[i] && stream_ok(s_stream[i])) G32(s_stream[i] + 0xA0) = G32(s_stream[i] + 0x9C) + 1u;
}
static volatile LONG s_music_changed;
int  cvs2_volume(int effects) { return (int)s_vol[effects & 1]; }
void cvs2_volume_set(int effects, int pct)
{
    pct = pct < 0 ? 0 : pct > 100 ? 100 : pct;
    if (InterlockedExchange(&s_vol[effects & 1], pct) == pct) return;
    cvs2_ini_put("sound", VOL_KEY[effects & 1], pct);
    if (!effects) s_music_changed = 1;
}
/* Round the game's "setvol": port and volume on the stack, the stream that calls in esi. A level is heard as the square of
 * its fraction (half way: -12 dB), as volume sliders are. */
void cvs2_music_setvol(void (*original)(void))
{
    uint32_t port = G32(g_esp + 4), o = g_esi; int v = (int)G32(g_esp + 8), i, p = cvs2_volume(0);
    if (stream_ok(o) && G32(o + 0x38) == port) {
        for (i = 0; i < 8 && s_stream[i] && s_stream[i] != o; i++) { }
        if (i < 8 && !s_stream[i]) { s_stream[i] = o; fprintf(stderr, "[MUSIC] stream %08X, the game's volume %d\n", o, v); }
    }
    v += p >= 100 ? 0 : p <= 0 ? -999 : (int)floor(400.0 * log10(p / 100.0) + 0.5);
    G32(g_esp + 8) = (uint32_t)(v < -999 ? -999 : v > 0 ? 0 : v);
    apu_music_begin(); original(); apu_music_end();   /* the voice whose volume this sets is the music's */
}
void cvs2_settings_frame(void)
{
    static int sfx = 100, n; static long offs; long o = apu_music_voice_offs(); int p = cvs2_volume(1);
    if (p != sfx) { sfx = p; apu_set_sfx_gain((float)(p / 100.0) * (float)(p / 100.0)); }
    /* again 4 times a second, and when the voice the music played on went off: a volume sent before a track plays is lost,
     * and this is what marks its voice as the music's */
    if (InterlockedExchange(&s_music_changed, 0) || o != offs || ++n >= 15) { offs = o; n = 0; music_again(); }
}

/* ---- Button Config -------------------------------------------------------------------------------------------------- */
#define CONFIG(pad) (CVS2_SAVED + 0x20u + 16u * (pad))
const char *const cvs2_action_name[CVS2_ACTIONS] = { "Light Punch", "Medium Punch", "Heavy Punch", "Light Kick", "Medium Kick", "Heavy Kick",
    "All Punches", "All Kicks", "LP + LK", "MP + MK", "HP + HK", "Taunt", "None" };
static const uint8_t DEF[CVS2_BUTTONS] = { 0, 1, 2, 3, 4, 5, 11, 12 };
static uint8_t s_mine[CVS2_BUTTONS]; static int s_own, s_ready;
extern int cvs2_net_shared(void), cvs2_net_watching(void);
extern int cvs2_net_config(int seat, uint8_t out[CVS2_BUTTONS]);              /* a session: that player's own; 0: not in one */
extern int cvs2_net_seat(void);                                               /* this PC's player in a session, else -1 */

static int parse(const char *t, uint8_t *c)
{
    for (int i = 0; i < CVS2_BUTTONS; i++) { char *e; long v = strtol(t, &e, 10); if (e == t || v < 0 || v >= CVS2_ACTIONS) return 0; c[i] = (uint8_t)v; t = *e ? e + 1 : e; }
    return 1;
}
static void put_config(int pad, const uint8_t *c) { for (int i = 0; i < CVS2_BUTTONS; i++) G16(CONFIG(pad) + 2 * i) = c[i]; }
static int get_config(int pad, uint8_t *c)
{
    for (int i = 0; i < CVS2_BUTTONS; i++) { uint16_t v = G16(CONFIG(pad) + 2 * i); if (v >= CVS2_ACTIONS) return 0; c[i] = (uint8_t)v; }
    return 1;
}
void cvs2_buttons_default(uint8_t *out) { memcpy(out, DEF, CVS2_BUTTONS); }
void cvs2_buttons_mine(uint8_t *out)
{
    if (!s_own && s_ready && !cvs2_net_shared() && get_config(0, out)) return;
    memcpy(out, s_own ? s_mine : DEF, CVS2_BUTTONS);
}
/* A room's server keeps it with your name (the newest wins: it follows you to another PC), as 8 hex digits, and gives a match both
 * players'. A bot plays with the defaults, which its moves are made for. */
static int is_bot(void) { const char *v = getenv("CVS2_BOT_KEY"); return v && *v; }
static void hex_of(const uint8_t *c, char *h) { for (int i = 0; i < CVS2_BUTTONS; i++) h[i] = "0123456789abc"[c[i] % CVS2_ACTIONS]; h[CVS2_BUTTONS] = 0; }
int cvs2_buttons_parse(const char *s, uint8_t *out)
{
    for (int i = 0; i < CVS2_BUTTONS; i++) { const char *d = "0123456789abc", *p = s[i] ? strchr(d, s[i]) : NULL; if (!p) return 0; out[i] = (uint8_t)(p - d); }
    return !s[CVS2_BUTTONS] || s[CVS2_BUTTONS] == ',';
}
void cvs2_buttons_hello(char *out, size_t n)
{
    char h[CVS2_BUTTONS + 1], t[32];
    out[0] = 0;
    if (is_bot()) { snprintf(out, n, "\nbuttons=-"); return; }
    if (!s_own) return;
    hex_of(s_mine, h); cvs2_ini_str("input", "buttons_t", "0", t, sizeof t);
    snprintf(out, n, "\nbuttons=%s\nbuttons_t=%lld", h, _atoi64(t));
}
void cvs2_buttons_set_seats(const char *arg)
{
    extern void cvs2_net_seats(const uint8_t a[8], const uint8_t b[8]);
    const char *c = strchr(arg, ','); uint8_t a[CVS2_BUTTONS], b[CVS2_BUTTONS];
    if (c && cvs2_buttons_parse(arg, a) && cvs2_buttons_parse(c + 1, b)) cvs2_net_seats(a, b);
}
static void keep_at(const uint8_t *c, long long when);
static void keep(const uint8_t *c)
{
    extern void cvs2_room_buttons_changed(const char *hex, long long t);
    char h[CVS2_BUTTONS + 1]; long long t = (long long)time(NULL);
    if (is_bot()) return;
    keep_at(c, t); hex_of(c, h); cvs2_room_buttons_changed(h, t);
}
void cvs2_buttons_from_server(const char *hex, long long t)
{
    uint8_t c[CVS2_BUTTONS];
    if (is_bot() || !cvs2_buttons_parse(hex, c)) return;
    keep_at(c, t); fprintf(stderr, "[BUTTONS] your Button Config from the room's server: %s\n", hex);
}
static void keep_at(const uint8_t *c, long long when)
{
    char t[64]; int n = 0;
    memcpy(s_mine, c, CVS2_BUTTONS); s_own = 1;
    for (int i = 0; i < CVS2_BUTTONS; i++) n += snprintf(t + n, sizeof t - n, i ? ",%d" : "%d", c[i]);
    cvs2_ini_put_str("input", "buttons", t);
    snprintf(t, sizeof t, "%lld", when); cvs2_ini_put_str("input", "buttons_t", t);
}
void cvs2_buttons_set(const uint8_t *c)
{
    keep(c);
    if (s_ready && !cvs2_net_shared()) put_config(0, c);                     /* in a session the other PC would not know: from the next one on */
}
void cvs2_buttons_loaded(void)
{
    uint8_t c[CVS2_BUTTONS];
    s_ready = 1;
    if (cvs2_net_shared()) { for (int i = 0; i < 2; i++) if (cvs2_net_config(i, c)) put_config(i, c); }
    else if (s_own) put_config(0, s_mine);
}
void cvs2_buttons_saved(void)
{
    int seat = cvs2_net_seat(); uint8_t c[CVS2_BUTTONS], was[CVS2_BUTTONS];
    if (!s_ready || seat > 1 || cvs2_net_watching() || !get_config(seat < 0 ? 0 : seat, c)) return;
    if (seat >= 0 && !cvs2_net_config(seat, was)) return;
    if (seat < 0) memcpy(was, s_own ? s_mine : DEF, CVS2_BUTTONS);
    if (memcmp(c, was, CVS2_BUTTONS)) keep(c);
}

/* ---- the keyboard --------------------------------------------------------------------------------------------------- */
#define KEYS 24
static const char *const KEY_ID[KEYS] = { "dpad_up", "dpad_down", "dpad_left", "dpad_right", "start", "back", "lthumb", "rthumb", "a", "b", "x", "y",
    "white", "black", "ltrigger", "rtrigger", "lstick_up", "lstick_down", "lstick_left", "lstick_right", "rstick_up", "rstick_down", "rstick_left", "rstick_right" };
static volatile int s_key[KEYS];
static int remap(size_t row, int slot, int vk) { return row >= KEYS ? vk : !slot ? s_key[row] : s_key[row] == xbox_key_map[row].vk[0] ? vk : 0; }
int  cvs2_key(int row) { return s_key[row]; }
static void key_put(int row, int vk) { s_key[row] = vk; if (vk == xbox_key_map[row].vk[0]) cvs2_ini_put_str("keys", KEY_ID[row], NULL); else cvs2_ini_put("keys", KEY_ID[row], vk); }
void cvs2_key_set(int row, int vk)
{
    int old = s_key[row];
    if (old == vk) return;
    for (int i = 0; i < KEYS; i++) if (i != row && s_key[i] == vk) key_put(i, old);
    key_put(row, vk);
}
void cvs2_keys_default(void) { for (int i = 0; i < KEYS; i++) if (s_key[i] != xbox_key_map[i].vk[0]) key_put(i, xbox_key_map[i].vk[0]); }

/* ---- rumble --------------------------------------------------------------------------------------------------------- */
extern void xbox_InputSetRumbleStrong(int on), xbox_InputSetRumbleMinMs(int ms);
static int s_strong;
int  cvs2_rumble_strong(void) { return s_strong; }
void cvs2_rumble_strong_set(int on) { s_strong = on != 0; cvs2_ini_put("input", "rumble_strong", s_strong); xbox_InputSetRumbleStrong(s_strong); }

void cvs2_settings_init(void)
{
    char t[64]; int i;
    for (i = 0; i < 2; i++) { int v = cvs2_ini_int("sound", VOL_KEY[i], 100); s_vol[i] = v < 0 ? 0 : v > 100 ? 100 : v; }
    cvs2_ini_str("input", "buttons", "", t, sizeof t);
    s_own = parse(t, s_mine);
    if (xbox_key_map_count == KEYS) {
        for (i = 0; i < KEYS; i++) { int v = cvs2_ini_int("keys", KEY_ID[i], -1); s_key[i] = v > 0 && v < 256 ? v : xbox_key_map[i].vk[0]; }
        { extern int cvs2_eo_fight(void); xbox_key_dpad_walks = cvs2_eo_fight; }
        xbox_key_remap = remap;
    }
    s_strong = cvs2_ini_int("input", "rumble_strong", 1) != 0;
    xbox_InputSetRumbleStrong(s_strong);
    i = cvs2_ini_int("input", "rumble_min_ms", 250);
    xbox_InputSetRumbleMinMs(i < 0 || i > 2000 ? 250 : i);
    if (!getenv("RECOMP_WINDOW_SCALE")) { snprintf(t, sizeof t, "%d", cvs2_ini_int("display", "window_scale", 2)); _putenv_s("RECOMP_WINDOW_SCALE", t); }
    if (!getenv("RECOMP_FULLSCREEN") && cvs2_ini_int("display", "fullscreen", 0)) _putenv_s("RECOMP_FULLSCREEN", "1");
}
