/* cvs2_live.c - the game's own Xbox Live, through Insignia (docs/INSIGNIA.md).
 *
 * The game brings its whole online side with it: signing in, Quick Match, OptiMatch, friends, rankings, and its own netcode.
 * The toolkit gives it a network card (nvnet.c), a router (nvnet_nat.c) and the player's own console (console_id.c). Here:
 *   - which files say who the console is: the folder Identity in the game's data folder
 *       eeprom.bin        the console's EEPROM, 256 bytes
 *       hddinfo.txt       its hard-drive key, as console tools write it ("XboxHDKey: ...")
 *       eepromkey.bin     the BIOS's EEPROM key: it proves the two above belong together
 *       titlekeys.bin     this game's signature keys, made from the player's BIOS
 *     and DiskConfig.bin beside that folder: the console drive's settings sectors, which hold the Xbox Live accounts.
 *     The same files as the other games with this kit. Without a proven identity nothing goes to the internet.
 *   - when the network card is there at all: only with an identity, and never in a room, a replay or a test. Those have to run
 *     the same on every PC, and a room's match has rollback instead.
 * Nothing in those files is ever written to a log. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>

#include "cvs2_region.h"
extern const char *cvs2_data_dir(void);
extern int  cvs2_ini_int(const char *sec, const char *key, int def);
extern void cvs2_ini_put(const char *sec, const char *key, int v);
extern int  nat_live_recent(unsigned ms), nat_live_match_recent(unsigned ms);
#ifndef _WIN32
extern const char *port_path(const char *path, char *out, size_t n);
#endif
static int s_on, s_files;

static void host_path(const char *name, char *out, size_t n)
{
    char t[MAX_PATH + 64];
    snprintf(t, sizeof t, "%s\\%s", cvs2_data_dir(), name);
#ifndef _WIN32
    port_path(t, out, n);
#else
    snprintf(out, n, "%s", t);
#endif
}
/* The file's path to the toolkit, unless a developer named another. 1: there is one. */
static int give(const char *name, const char *var)
{
    char p[1100]; const char *v = getenv(var); FILE *f;
    if (v && *v) return 1;
    host_path(name, p, sizeof p);
    if (!(f = fopen(p, "rb"))) return 0;
    fclose(f);
    _putenv_s(var, p);
    return 1;
}
static int give_hdkey(void)
{
    char p[1100], line[256], key[33]; FILE *f; int n = 0; const char *v = getenv("RECOMP_XBOX_HDKEY");
    if (v && *v) return 1;
    host_path("Identity\\hddinfo.txt", p, sizeof p);
    if (!(f = fopen(p, "r"))) return 0;
    while (n < 32 && fgets(line, sizeof line, f)) {
        const char *q = strstr(line, "XboxHDKey");
        if (q) for (n = 0, q += 9; *q && n < 32; q++) if ((*q >= '0' && *q <= '9') || (*q >= 'a' && *q <= 'f') || (*q >= 'A' && *q <= 'F')) key[n++] = *q;
    }
    fclose(f);
    key[n] = 0;
    if (n == 32) _putenv_s("RECOMP_XBOX_HDKEY", key);
    SecureZeroMemory(line, sizeof line); SecureZeroMemory(key, sizeof key);
    return n == 32;
}

/* Voice chat: the game's own, over an emulated headset (usb_xblc.c). The microphone stays closed until the player turns it on. */
static const struct { const char *key; int def, max; } VOICE[4] = { { "microphone", 0, 2 }, { "level", 100, 200 }, { "noise", 2, 3 }, { "volume", 100, 200 } };
int cvs2_voice(int what)                                                       /* 0 microphone: off, always, push to talk; 1 its level; 2 noise gate; 3 the others' volume */
{
    int v = cvs2_ini_int("voice", VOICE[what].key, VOICE[what].def);
    return v < 0 || v > VOICE[what].max ? VOICE[what].def : v;
}
void cvs2_voice_apply(void)
{
    extern void xbox_mic_set(int mode, int volume, int auto_level, int noise, int echo), apu_set_chat_gain(float g);
    xbox_mic_set(cvs2_voice(0), cvs2_voice(1), 1, cvs2_voice(2), 1);
    apu_set_chat_gain((float)cvs2_voice(3) / 100.0f);
}
void cvs2_voice_set(int what, int v) { cvs2_ini_put("voice", VOICE[what].key, v); if (s_on) cvs2_voice_apply(); }

int cvs2_live_ready(void) { return s_files; }                                  /* the identity's files are there (proven or not: console_id.c) */
int cvs2_live_on(void) { return s_on; }                                        /* the game has a network card in this run */
int cvs2_live_busy(void) { return s_on && nat_live_recent(20000); }            /* signed in, or signing in */
int cvs2_live_match(void) { return s_on && nat_live_match_recent(5000); }      /* playing another console */

/* A save is signed with the console's key for this game, 16 zeros without an identity. Setup Insignia brings the real one, for Xbox
 * Live; with it every save made before would be "Unable to load game". So saves keep the zeros, in a spare place of the kernel's
 * data. key: the console's key; returns the one to sign with. */
uint32_t cvs2_save_key(uint32_t key)
{
    extern ptrdiff_t xbox_GetMemoryOffset(void);
    uint32_t va = (key & ~0xFFFu) + 0xFE0;
    memset((void *)((uintptr_t)va + xbox_GetMemoryOffset()), 0, 16);
    return va;
}

/* The game opens the Xbox dashboard: to make an account, or for network trouble. There is none here, and the launch would end the
 * game. It is told that it did not work, and the settings menu opens where Xbox Live is explained. sp: a path (0: the dashboard),
 * then what the dashboard is to do. */
int cvs2_live_dashboard(uint32_t sp)
{
    extern void cvs2_overlay_open_live(void); extern ptrdiff_t xbox_GetMemoryOffset(void);
    const uint32_t *a = (const uint32_t *)((uintptr_t)sp + xbox_GetMemoryOffset());
    if (a[1]) return 0;
    fprintf(stderr, "[LIVE] the game wants the Xbox dashboard (%u)\n", a[2] ? *(const uint32_t *)((uintptr_t)a[2] + xbox_GetMemoryOffset()) : 0);
    cvs2_overlay_open_live();
    return 1;
}

/* The sign-in box is about to open it (7: make an account). */
int cvs2_live_dash_box(uint32_t what)
{
    extern void cvs2_overlay_open_live(void);
    fprintf(stderr, "[LIVE] the sign-in box wants the Xbox dashboard (%u)\n", what);
    cvs2_overlay_open_live();
    return 1;
}

/* After the netplay, the replays and the bot have read what this run is for. CVS2_LIVE=0: never; 1: the network card also without an
 * identity, for a test (the router then lets nothing out). */
void cvs2_live_init(void)
{
    extern int cvs2_net_on(void), cvs2_net_watching(void), cvs2_replay_on(void), cvs2_room_active(void);
    const char *e = getenv("CVS2_LIVE"), *n; char p[1100]; int force = e && *e == '1', off = e && *e == '0';
    int other = cvs2_net_on() || cvs2_net_watching() || cvs2_replay_on() || cvs2_room_active()
        || ((n = getenv("CVS2_NET_PLAY")) && *n) || ((n = getenv("CVS2_NET_RECORD")) && *n) || ((n = getenv("CVS2_NET_SYNCTEST")) && *n);
    { extern int cvs2_account_enabled(void); if (cvs2_account_enabled()) other = off = 0; }     /* Setup Insignia's recovery run (cvs2_account.c) */
    _putenv_s("RECOMP_NET", "0");
#ifndef CVS2_NET_HOOKS                                                         /* online is the USA version's */
    (void)p; (void)force; (void)other; (void)off;
    return;
#else
    s_files = give("Identity\\eeprom.bin", "RECOMP_XBOX_EEPROM");
    if (s_files) { int k = give_hdkey(); s_files = give("Identity\\eepromkey.bin", "RECOMP_XBOX_EEPROM_KEY_FILE") || k; }
    if (other || off || !(force || (s_files && cvs2_ini_int("insignia", "on", 1)))) return;
    give("Identity\\titlekeys.bin", "RECOMP_XBOX_TITLE_KEYS");
    if (!getenv("RECOMP_DISK_CONFIG")) {                                       /* made when the game first writes to it */
        host_path("DiskConfig.bin", p, sizeof p); _putenv_s("RECOMP_DISK_CONFIG", p);
    }
    _putenv_s("RECOMP_NET", "1");
    _putenv_s("RECOMP_NET_LINK", "0");                                         /* the game has no System Link: nothing on the LAN */
    if (cvs2_ini_int("voice", "headset", 1)) _putenv_s("RECOMP_USB_XBLC", "hub");   /* player 1's Xbox Live Communicator; only here: a room's pads stay as they were */
    cvs2_voice_apply();
    s_on = 1;
    fprintf(stderr, "[LIVE] network card on%s\n", s_files ? "" : " (a test: no console identity)");
#endif
}
