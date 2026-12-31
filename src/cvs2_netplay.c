/* cvs2_netplay.c - rollback netplay (docs/ROLLBACK.md), and recording a game's inputs and replaying them.
 *
 * One call of the game's loop body (config/addresses.json, frame_top) is one frame. The pads reach the game through the raw
 * entries that pad_fill writes from XInput; everything after that is the game's own code. So: same entries, same frames, if
 * nothing else the game reads differs from run to run. This finds what does.
 *
 *   CVS2_NET_RECORD=<file>   every pad poll's raw entries, and at the top of each frame a hash of each 1 KB of .data
 *   CVS2_NET_PLAY=<file>     feeds them back, says at which frame each block of memory first differs, and ends the game
 *   CVS2_NET_DUMP=<n>,<n>..  with either: .data as it is at the top of these frames, in <file>.rec.<n> or <file>.play.<n>
 *   CVS2_NET_TURBO=1         no wait for the screen
 *   CVS2_NET_SYNCTEST=<n>    in a fight, after every frame: back n frames, run them again without drawing or sound, and compare.
 *                            With CVS2_NET_PLAY: what the frames run again made is kept, as in a real rollback, and the replay compares
 *   CVS2_NET=...             two PCs: see net_frame. In a lobby's room (src/cvs2_room.c): lob_init, watch_frame
 * USA only: the hooks are not in the other regions' code. Off (one test of a variable per frame) without the variables. */
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#include <windows.h>
#include <shellapi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cvs2_settings.h"
#include "cvs2_replay.h"
#include "cvs2_net.h"
#include "cvs2_netquality.h"
#include "cvs2_region.h"                              /* CVS2_NET_HOOKS where the hooks are in the code */

extern ptrdiff_t g_xbox_mem_offset;
#define GP(a) ((uint8_t *)g_xbox_mem_offset + (uint32_t)(a))
#define DATA_LO  0x002C4BC0u
#define DATA_HI  0x006A3460u                         /* the end of .data, rounded down to a block */
#define BLOCK    1024u
#define NBLOCKS  ((DATA_HI - DATA_LO) / BLOCK)
#define RAW_PADS 0x00562DA0u                         /* four entries of 0x34 bytes */
#define RAW_SIZE (4u * 0x34u)

static enum { OFF, RECORD, PLAY, SYNC } s_mode;
static FILE *s_f;
static char s_name[MAX_PATH];
static uint32_t s_frame, s_dump[16], s_first[NBLOCKS], s_times[NBLOCKS];
static int s_fast, n_watch; static int walk_pads(void); static void sounds_report(void), net_pads(void), write_pads(uint32_t), net_init(const char *); static int n_on;
static int s_ndump, s_turbo, s_sync; static double s_ms; static uint32_t s_checked, s_skipped, s_bad;

#define RING 16
static uint8_t s_in[RING][RAW_SIZE];                 /* the raw entries of the last frames */
static uint32_t s_fighters, s_unsafe;                /* in it: fighters who took their input (2 in a fight), loads and frees */
static uint32_t s_run, s_polls;                      /* the frame being run; pad polls in it */

static uint32_t s_phase[8];                          /* frames of a fight by its phase: 3 the intro, 4 the fighting */
static uint32_t s_why[8];                            /* new texture, freed one, file asked for, own loop; frames: no fighters, one of those, loader busy, polls */
void cvs2_net_fighter(void) { s_fighters++; }
extern int cvs2_net_fast(void);
void cvs2_net_unsafe(uint32_t va)
{
    static int n; s_unsafe++; s_why[va == 0x26830 ? 0 : va == 0x269D0 ? 1 : va == 0x17880 ? 2 : 3]++;
    if (cvs2_net_fast() && n++ < 20) fprintf(stderr, "[NET] a frame run again came to %06X (frame %u)\n", va, s_run);
}
static int s_quick;                                  /* frames without waiting for the screen: the way to the character select, a spectator catching up */
int cvs2_net_turbo(void) { return s_turbo || s_quick; }

static void block_hashes(uint32_t *out)
{
    for (uint32_t b = 0; b < NBLOCKS; b++) {
        const uint8_t *p = GP(DATA_LO + b * BLOCK); uint64_t h = 0xCBF29CE484222325ull, w;
        for (int i = 0; i < (int)BLOCK; i += 8) { memcpy(&w, p + i, 8); h = (h ^ w) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
        out[b] = (uint32_t)(h >> 32);
    }
}

static void finish(const char *why)
{
    uint32_t bad = 0;
    fprintf(stderr, "[NET] replay over at frame %u: %s\n", s_frame, why);
    if (s_sync) fprintf(stderr, "[NET] fight frames: intro %u, fighting %u, other %u\n", s_phase[3], s_phase[4], s_phase[0] + s_phase[1] + s_phase[2] + s_phase[5] + s_phase[6] + s_phase[7]);
    if (s_sync) fprintf(stderr, "[NET] %u rollbacks of %d frames, %.2f ms each\n", s_checked, s_sync, s_checked ? s_ms / s_checked : 0.0);
    sounds_report();
    for (uint32_t b = 0; b < NBLOCKS; b++) if (s_times[b]) {
        bad++; fprintf(stderr, "[NET] differs %08X first at frame %u, in %u frames\n", DATA_LO + b * BLOCK, s_first[b], s_times[b]);
    }
    fprintf(stderr, "[NET] %u of %u blocks differ\n", bad, (unsigned)NBLOCKS);
    { extern void cvs2_diag_flush(void); cvs2_diag_flush(); } ExitProcess(0);
}

/* The next record in a replay must be of this kind: the game polls the pads and starts frames in one order. */
static void expect(int kind)
{
    int c = fgetc(s_f);
    if (c == EOF) finish("the recording ended");
    if (c != kind) finish(kind == 'F' ? "a frame began where the recording has a pad poll" : "a pad poll where the recording has a frame");
}

static void cvs2_net_frame_top(void)
{
    static uint32_t now[NBLOCKS], rec[NBLOCKS];
    if (s_mode == OFF || s_mode == SYNC) return;
    for (int i = 0; i < s_ndump; i++) if (s_dump[i] == s_frame) {
        char n[MAX_PATH + 32]; FILE *d; snprintf(n, sizeof n, "%s.%s.%u", s_name, s_mode == PLAY ? "play" : "rec", s_frame);
        if ((d = fopen(n, "wb")) != NULL) { fwrite(GP(DATA_LO), 1, DATA_HI - DATA_LO, d); fclose(d); }
    }
    block_hashes(now);
    if (s_mode == RECORD) { fputc('F', s_f); fwrite(now, 4, NBLOCKS, s_f); if (s_frame % 60 == 0) fflush(s_f); }
    else {
        expect('F');
        if (fread(rec, 4, NBLOCKS, s_f) != NBLOCKS) finish("the recording ended");
        for (uint32_t b = 0; b < NBLOCKS; b++) if (now[b] != rec[b] && !s_times[b]++) s_first[b] = s_frame;
    }
    s_frame++;
}

/* Why the game takes nothing from the pads just now: 1 the room's chat has them, 2 another window is in front, 3 a menu of this port's. */
static volatile int s_pad_off; volatile int cvs2_pad_behind;
int cvs2_net_pad_off(void) { return s_pad_off; }
static void room_pads(void)
{
    extern int cvs2_panel_pad(uint32_t b, int playing), cvs2_panel_typing(void); uint32_t b = 0; int i, off;
    for (i = 0; i < 4; i++) if (GP(RAW_PADS + i * 0x34)[0] == 1) b |= *(uint32_t *)GP(RAW_PADS + i * 0x34 + 8);
    off = cvs2_panel_pad(b, n_on) | (cvs2_panel_typing() != 0);
    if (off) for (i = 0; i < 4; i++) memset(GP(RAW_PADS + i * 0x34 + 8), 0, 0x34 - 8);
    s_pad_off = off ? 1 : cvs2_pad_behind ? 2 : 0;
}

void cvs2_net_pads(void)                             /* the raw entries have just been filled */
{
    s_polls++;
    { extern void cvs2_account_tick(void); cvs2_account_tick(); }        /* a run that only recovers an Xbox Live account */
    room_pads();
    if (walk_pads()) return;
    if (n_on || n_watch) { net_pads(); return; }
    if (s_mode == OFF || s_mode == SYNC) { memcpy(s_in[s_run % RING], GP(RAW_PADS), RAW_SIZE); return; }
    if (s_mode == RECORD) { fputc('P', s_f); fwrite(GP(RAW_PADS), 1, RAW_SIZE, s_f); }
    else {
        uint8_t e[RAW_SIZE];
        expect('P');
        if (fread(e, 1, RAW_SIZE, s_f) != RAW_SIZE) finish("the recording ended");
        memcpy(GP(RAW_PADS), e, RAW_SIZE);
    }
    memcpy(s_in[s_run % RING], GP(RAW_PADS), RAW_SIZE);
}

/* ---- the state of a game, and running frames again ----
 *
 * What a frame's logic reads and writes: .data, less what belongs to the console's libraries, the drawing, the sound and the
 * file loader. Those are not taken back: they stand for things outside (textures made, sounds playing, files read). */
#define G32(a) (*(volatile uint32_t *)GP(a))
#define G16(a) (*(volatile uint16_t *)GP(a))
#ifndef RECOMP_REGS_SLOT   /* Android: port/include/recomp_regs.h */
extern __declspec(thread) uint32_t g_esp;
#endif
static const struct { uint32_t lo, hi; } s_rg[] = {
    { 0x2CF140, 0x32E3C0 }, { 0x3382B0, 0x338F60 }, { 0x339400, 0x33AC60 }, { 0x360280, 0x38B0A0 }, { 0x421060, 0x4A9070 },
    { 0x500060, 0x562D40 }, { 0x562F60, 0x5751E0 }, { 0x5751F0, 0x575530 }, { 0x575560, 0x576360 }, { 0x576FC0, 0x5ACD9C },
    { 0x5B53C0, 0x5DD420 }, { 0x5DD428, 0x600060 }, { 0x602060, 0x680560 }, { 0x681460, 0x68C1A0 } };
#define NRG (sizeof s_rg / sizeof s_rg[0])
static uint8_t *s_state[RING], *s_truth; static uint32_t s_size; static uint8_t s_safe[RING];
#define MAXD 4000
static struct { uint32_t va, n, was, now, first; } s_df[MAXD]; static int s_ndf;

int cvs2_net_fast(void) { return s_fast; }
int cvs2_net_pads_again(void) { if (!s_fast) return 0; if (n_on || n_watch) { write_pads(s_run); return 1; } memcpy(GP(RAW_PADS), s_in[s_run % RING], RAW_SIZE); return 1; }

static CvS2Match s_m; typedef char match_fits[sizeof(CvS2Match) <= CVS2_MATCH_STATE ? 1 : -1];
static void state_copy(uint8_t *b, int load)
{
    for (size_t i = 0; i < NRG; i++) { size_t n = s_rg[i].hi - s_rg[i].lo; if (load) memcpy(GP(s_rg[i].lo), b, n); else memcpy(b, GP(s_rg[i].lo), n); b += n; }
    cvs2_replay_state(b, load);                      /* after the game's: how far the match is recorded */
    b += CVS2_REPLAY_STATE; if (load) memcpy(&s_m, b, sizeof s_m); else memcpy(b, &s_m, sizeof s_m);
}

/* Online the state before a frame is wanted for two things only: to go back there, which can only be to a frame that was run on a guess of
 * the other player's buttons, and for the checksum both PCs compare every 60 frames. Copying it (2.7 MB) takes a phone 3 ms, so it is
 * not done for a frame whose buttons are here. */
static uint32_t s_state_of[RING], c_saved;           /* which frame's state is in each place, plus 1 */
static void state_keep(uint32_t f, int guessed, uint32_t check)
{
    if (!guessed && f % 60 != check % 60) return;
    state_copy(s_state[f % RING], 0); s_state_of[f % RING] = f + 1; c_saved++;
}

/* Every sound the game starts is a command of five words put in one queue (0x576560) for the sound thread: what (1 sounds and voices,
 * 2-5 streams, music, volumes), do what (sounds: 0 play, 1 stop, 2 change), which one, then its volume and place. The fifth, and the
 * fourth of some, hold what was on the stack. Frames that are run again only say what they want; when all have run, that is compared
 * with what was sent the first time: a sound that should not have begun is stopped, and what is missing is sent. Often the same sound
 * is due a frame or two later than guessed: so a stop waits two frames, and a sound asked for in that time simply goes on. */
#define SNDS 32
typedef struct { uint32_t w[4]; uint8_t ok; } Snd;
#define PLAY(s) ((s)->w[0] == 1 && (s)->w[1] == 0)
typedef struct { uint32_t frame, n; Snd s[SNDS]; } SndFrame;
static SndFrame s_snd[RING], s_new[RING]; static int s_flush;
static uint32_t s_snd_sent, s_snd_kept, s_snd_moved, s_snd_new, s_snd_cut, s_snd_stays, s_snd_wrong, s_snd_full, s_snd_by[8]; static FILE *s_sndlog;
static struct { uint32_t id, vol, due; } s_cut[SNDS]; static uint32_t s_ncut;
static void sounds_cut(uint32_t f), sounds_look(uint32_t f);
static int snd_goes_on(uint32_t id)                  /* it plays already, begun on a wrong guess a moment ago */
{
    for (uint32_t i = 0; i < s_ncut; i++) if (s_cut[i].id == id) { s_cut[i] = s_cut[--s_ncut]; s_snd_moved++; return 1; }
    return 0;
}
static void sound_frame(uint32_t f)                  /* frame f is about to run, for the first time or again */
{
    SndFrame *o = &s_snd[f % RING];
    if (s_fast) { s_new[f % RING].frame = f; s_new[f % RING].n = 0; return; }
    if (s_sndlog && o->frame != f) for (uint32_t i = 0; i < o->n; i++) fprintf(s_sndlog, "F %u %u %u %08X %08X\n", o->frame, o->s[i].w[0], o->s[i].w[1], o->s[i].w[2], o->s[i].w[3]);   /* no longer changed by anything */
    o->frame = f; o->n = 0;
    if (s_ncut) sounds_cut(f);
    if (s_sndlog) sounds_look(f);
}
int cvs2_net_sound(uint32_t cmd)                     /* 0: not sent */
{
    Snd c = { { G32(cmd), G32(cmd + 4), G32(cmd + 8), G32(cmd + 12) }, 0 }; SndFrame *o = s_fast ? &s_new[s_run % RING] : &s_snd[s_run % RING];
    if (s_flush) return 1;
    if ((c.w[0] == 1 && c.w[1] == 1) || (c.w[0] == 4 && c.w[1] != 1)) c.w[3] = 0;       /* not set by the game */
    if (o->n < SNDS) o->s[o->n++] = c; else s_snd_full++;
    if (s_fast || (PLAY(&c) && s_ncut && snd_goes_on(c.w[2]))) return 0;
    if (s_sndlog) fprintf(s_sndlog, "S %u %u %u %08X %08X\n", s_run, c.w[0], c.w[1], c.w[2], c.w[3]);
    s_snd_sent++; s_snd_by[c.w[0] & 7]++;
    return 1;
}
#ifdef CVS2_NET_HOOKS
static void sound_send(uint32_t a, uint32_t b, uint32_t c, uint32_t d, char why)
{
    uint32_t at; const uint32_t w[5] = { a, b, c, d, 0 };
    if (s_sndlog) fprintf(s_sndlog, "%c %u %u %u %08X %08X\n", why, s_run, a, b, c, d);
    g_esp -= 20; at = g_esp; for (int i = 0; i < 5; i++) G32(at + (uint32_t)i * 4) = w[i];
    g_esp -= 4; G32(g_esp) = at; g_esp -= 4; G32(g_esp) = 0; s_flush = 1; CVS2_FN_NET_SOUND(); s_flush = 0; g_esp += 24;
    s_snd_sent++; s_snd_by[a & 7]++;
}
#else
static void sound_send(uint32_t a, uint32_t b, uint32_t c, uint32_t d, char why) { (void)a; (void)b; (void)c; (void)d; (void)why; }
#endif
static int snd_same(const Snd *a, const Snd *b)      /* a sound's volume and place may differ a little: it is the same sound */
{
    return a->w[0] == b->w[0] && a->w[1] == b->w[1] && a->w[2] == b->w[2] && (PLAY(a) || a->w[3] == b->w[3]);
}
static int snd_wanted(uint32_t id, uint32_t f)       /* the same sound, rightly begun a moment before: a stop would take that too */
{
    for (uint32_t k = 1; k < RING && k <= f; k++) {
        const SndFrame *o = &s_snd[(f - k) % RING];
        if (o->frame == f - k) for (uint32_t i = 0; i < o->n; i++) if (PLAY(&o->s[i]) && ((o->s[i].w[2] ^ id) & 0x7F7F7Fu) == 0) return 1;
    }
    return 0;
}
static int snd_heard(uint32_t id)                    /* test: how many of it the sound driver has in its list of what plays (0x355A0 walks the same) */
{
    uint32_t port = id >> 16 & 0x7F, e = 0, b, h, v; int n = 0;
    if (port < 8) e = 0x576858u + port * 0x28; else for (uint32_t a = 0x576858u; a < 0x576AD8u; a += 0x28) if (G32(a + 0x18) == port) { e = a; break; }
    if (!e || !(b = G32(e + 0xC)) || !(h = G32(b + 0x4C))) return 0;
    for (v = G32(h); v && v != h && n < 99; v = G32(v)) n += G32(v + 0xC) == (id & 0x7F) && G32(v + 0x10) == (id >> 8 & 0x7F);
    return n;
}
static struct { uint32_t id, f; int was; } s_look[8];
static void sounds_cut(uint32_t f)
{
    for (uint32_t i = 0; i < s_ncut; ) {
        uint32_t id = s_cut[i].id, vol = s_cut[i].vol;
        if (s_cut[i].due > f) { i++; continue; }
        s_cut[i] = s_cut[--s_ncut];
        if (snd_wanted(id, f)) { s_snd_stays++; if (s_sndlog) fprintf(s_sndlog, "K %u 1 0 %08X %08X\n", f, id, vol); }
        else {
            if (s_sndlog) { s_look[s_snd_cut % 8].id = id; s_look[s_snd_cut % 8].f = f + 4; s_look[s_snd_cut % 8].was = snd_heard(id); }
            s_snd_cut++; sound_send(1, 1, id, 0, 'C');
        }
    }
}
static void sounds_look(uint32_t f)
{
    for (int i = 0; i < 8; i++) if (s_look[i].f && s_look[i].f <= f) { fprintf(s_sndlog, "V %u %d %d %08X 0\n", f, s_look[i].was, snd_heard(s_look[i].id), s_look[i].id); s_look[i].f = 0; }
}
static void sounds_settle(uint32_t from, uint32_t to)                 /* frames from .. to - 1 have been run again */
{
    uint32_t f, g, i, k;
    for (f = from; f < to; f++) for (i = 0; i < s_snd[f % RING].n; i++) s_snd[f % RING].s[i].ok = 0;
    for (int pass = 0; pass < 2; pass++)             /* first the same frame, then a sound that only moved by some frames */
        for (f = from; f < to; f++) for (i = 0; i < s_new[f % RING].n; i++) {
            Snd *n = &s_new[f % RING].s[i];
            for (g = pass ? from : f; !n->ok && g < (pass ? to : f + 1); g++) for (k = 0; !n->ok && k < s_snd[g % RING].n; k++) {
                Snd *o = &s_snd[g % RING].s[k];
                if (!o->ok && (!pass || PLAY(n)) && snd_same(o, n)) { o->ok = n->ok = 1; if (pass) s_snd_moved++; else s_snd_kept++; }
            }
        }
    for (f = from; f < to; f++) for (i = 0; i < s_snd[f % RING].n; i++) {
        const Snd *o = &s_snd[f % RING].s[i]; if (o->ok) continue;
        if (!PLAY(o)) { s_snd_wrong++; if (s_sndlog) fprintf(s_sndlog, "W %u %u %u %08X %08X\n", f, o->w[0], o->w[1], o->w[2], o->w[3]); }
        else {
            if (s_ncut == SNDS) { s_cut[0].due = 0; sounds_cut(0); }
            s_cut[s_ncut].id = o->w[2]; s_cut[s_ncut].vol = o->w[3]; s_cut[s_ncut++].due = to + 2;
        }
    }
    for (f = from; f < to; f++) {
        for (i = 0; i < s_new[f % RING].n; i++) { const Snd *n = &s_new[f % RING].s[i]; if (!n->ok && !(PLAY(n) && s_ncut && snd_goes_on(n->w[2]))) { s_snd_new++; sound_send(n->w[0], n->w[1], n->w[2], n->w[3], 'N'); } }
        s_snd[f % RING] = s_new[f % RING];
    }
}

static int in_fight(void)                            /* and no file is being loaded */
{
    if (s_fighters < 2) { s_why[4]++; return 0; }     /* 4 where the game's speed runs the logic twice in a frame */
    { uint32_t s = G32(0x646640u); s_phase[s ? GP(s)[4] & 7 : 0]++; }
    s_why[5] += s_unsafe != 0; s_why[6] += G16(0x5DD420u) != G16(0x5DD422u) || GP(0x5DD424u)[0]; s_why[7] += s_polls != 1;
    return !s_unsafe && G16(0x5DD420u) == G16(0x5DD422u) && !GP(0x5DD424u)[0] && s_polls == 1;
}

static void run_again(void (*orig)(void), uint32_t f)
{
    s_run = f; s_fast = 1; sound_frame(f); g_esp -= 4; G32(g_esp) = 0x000307F0u; orig(); s_fast = 0;
}

static void state_diff(void)
{
    const uint8_t *b = s_truth; int any = 0;
    for (size_t i = 0; i < NRG; i++) for (uint32_t a = s_rg[i].lo; a < s_rg[i].hi; a += 4, b += 4) {
        uint32_t was, now = G32(a); int k;
        memcpy(&was, b, 4); if (was == now) continue;
        any = 1; for (k = 0; k < s_ndf && s_df[k].va != a; k++) { }
        if (k == s_ndf) { if (k == MAXD) continue; s_ndf++; s_df[k].va = a; s_df[k].was = was; s_df[k].now = now; s_df[k].first = s_frame; }
        s_df[k].n++;
    }
    s_bad += any;
}

static void sounds_report(void)
{
    fprintf(stderr, "[NET] sounds: %u commands sent (by kind", s_snd_sent); for (int k = 0; k < 8; k++) fprintf(stderr, " %u", s_snd_by[k]);
    fprintf(stderr, "); in frames run again %u held back, %u moved, %u new, %u begun wrongly and cut off, %u left on, %u other commands wrong, %u lost\n", s_snd_kept, s_snd_moved, s_snd_new, s_snd_cut, s_snd_stays, s_snd_wrong, s_snd_full);
    if (s_sndlog) fflush(s_sndlog);
}

static void sync_report(void)
{
    fprintf(stderr, "[NET] synctest at frame %u: %u checked, %u skipped, %u differ in %d words; back %d frames %.2f ms each time, state %u KB\n",
            s_frame, s_checked, s_skipped, s_bad, s_ndf, s_sync, s_checked ? s_ms / s_checked : 0.0, s_size / 1024);
    fprintf(stderr, "[NET] why not: %u frames without both fighters; in fights %u with a texture or file call (new %u, freed %u, file %u, own loop %u in all), %u loader busy, %u other pad polls\n",
            s_why[4], s_why[5], s_why[0], s_why[1], s_why[2], s_why[3], s_why[6], s_why[7]);
    fprintf(stderr, "[NET] fight frames by phase:"); for (int k = 0; k < 8; k++) fprintf(stderr, " %u", s_phase[k]); fprintf(stderr, "\n");
    { uint32_t s = G32(0x646640u); if (s) { fprintf(stderr, "[NET] scene"); for (int k = 0; k < 16; k++) fprintf(stderr, " %02X", GP(s)[k]); fprintf(stderr, ", fighters %u\n", s_fighters); } }
    for (int k = 0; k < s_ndf; k++) fprintf(stderr, "[NET] word %08X %u times, first at frame %u: %08X became %08X\n", s_df[k].va, s_df[k].n, s_df[k].first, s_df[k].was, s_df[k].now);
}

static void sync_frame(void (*orig)(void))
{
    static uint32_t s_frame;                         /* its own count: a replay has one too */
    uint32_t n = (uint32_t)s_sync, f, t; int ok = 1; LARGE_INTEGER a, b, q;
    state_copy(s_state[s_frame % RING], 0);
    s_run = s_frame; sound_frame(s_frame); s_polls = s_fighters = s_unsafe = 0; orig();
    s_safe[s_frame % RING] = (uint8_t)in_fight(); t = ++s_frame;
    if (t <= n) return;
    for (f = t - n; f < t; f++) ok &= s_safe[f % RING];
    if (!ok) s_skipped++;
    else {
        state_copy(s_truth, 0);
        QueryPerformanceCounter(&a);
        state_copy(s_state[(t - n) % RING], 1);
        for (f = t - n; f < t; f++) run_again(orig, f);
        sounds_settle(t - n, t);
        QueryPerformanceCounter(&b); QueryPerformanceFrequency(&q); s_ms += (double)(b.QuadPart - a.QuadPart) * 1000 / q.QuadPart;
        s_checked++;
        if (s_mode == SYNC) { state_diff(); state_copy(s_truth, 1); }
    }
    if (t % 300 == 0 && s_mode == SYNC) sync_report();
}

/* ---- two PCs ----
 *
 * After mvc2_pc/src/mvc2_netplay.c (delay, rollback, packets, pace, desync check). Each PC runs the whole game; what they send
 * each other is the 32 bits of buttons of their own player, by frame. In a fight a frame runs at once with a guess for the other
 * player (what they held last), and when their buttons turn out different the game goes back to that frame and runs again from it.
 * Everywhere else (menus, loading) a frame waits for them.
 *
 *   CVS2_NET=host[:port] | join:<address>[:port]    UDP, 7100
 *   CVS2_NET_DELAY=<n>       frames between pressing and the game; without it: by the ping (auto_delay)
 *   CVS2_NET_MAXRB=<n>       most frames to go back (8)
 *   Tests: CVS2_NET_SIMLAG=<ms>[:<jitter ms>] and CVS2_NET_SIMLOSS=<percent> on what this PC sends; CVS2_NET_FUZZ=<seed> random
 *   buttons in fights; CVS2_NET_TESTHP=<n>, the same on both: nobody has more health than that, for short matches; CVS2_NET_DIR=<folder> the state at a check that differs */
#define NIN 256
#define MAGIC 0x32535643u                            /* "CVS2" */
enum { P_HELLO = 1, P_WELCOME, P_INPUT };
typedef struct {
    uint32_t magic, type, build, flags, delay, frame, ack, first, count, hash_frame; uint64_t hash;
    int32_t adv, late, delay_now; uint32_t ts, ts_echo, hold, seq, match; uint64_t in[64], clock; uint8_t config[8]; int32_t can_redo, pad_;
} Pkt;
static int n_seats;                                  /* the room gave both */
static uint8_t n_config[2][8];                       /* each player's own Button Config, told at the greeting (cvs2_settings.c) */
static volatile LONG n_want = -2; static int n_judge; /* a delay asked for in the menu: -1 automatic, -2 none; this frame's time counts */
int cvs2_net_on(void);
static uint64_t n_clock;                              /* the host's date and time when it started, for both */
#define LATE_NONE 127
static int n_can_redo = 5, n_their_redo = 5;         /* frames this PC, and the other, can run again in time (redo_look) */
static int n_auto = 1, n_late = LATE_NONE, n_their_late = LATE_NONE, n_their_delay = 2; static uint32_t n_pings[31], n_npings, n_ping;
static int n_host, n_seat, n_up, n_delay = 2, n_maxrb = 8, n_lag, n_jit, n_loss; static uint32_t n_fuzz;
static SOCKET n_sock; static struct sockaddr_in n_peer; static int n_have;
static uint64_t n_in[2][NIN], n_used[NIN], n_last, n_cur[2]; static uint32_t n_inf[2][NIN];          /* buttons by player and frame; whose frame a slot holds, +1; what the other's were taken for */
static uint32_t n_f, n_conf, n_acked, n_theirs, n_next, n_back = ~0u, n_rtt, n_pts, n_quiet; static int32_t n_adv; static DWORD n_pts_at, n_rx;
static uint32_t n_hdr = 0x00026301u; static int n_take;  /* n_hdr: a pad's first four bytes as this game's library makes them */
static uint32_t c_gave, c_rb, c_rbf, c_deep, c_stall, c_unsafe, c_diff, c_same, c_out; static double c_ms, c_top;
static uint32_t n_hf[2][8]; static uint64_t n_hv[2][8]; static uint32_t n_hnext = 60; static uint8_t *n_keep[4]; static uint32_t n_keepf[4];
static const char *n_dir;
static struct { DWORD due; Pkt k; } n_q[256]; static int n_qn;

static uint32_t l_match, l_start;                    /* the room's match, 0 without one; the first frame with players' buttons (walk_top) */
static int n_session, n_port;                       /* a session is this run's (cvs2_net_session) */
int cvs2_net_on(void) { return n_on; }
/* The game's GetLocalTime (a Versus fight puts it in its replay): the host's clock, counted on in frames, or two PCs would
 * write down two times. */
int cvs2_net_clock(uint32_t out)
{
    FILETIME ft; SYSTEMTIME t; uint64_t v = n_clock + (uint64_t)s_run * 10000000 / 60;
    if (!n_on && !n_watch) return 0;
    ft.dwLowDateTime = (DWORD)v; ft.dwHighDateTime = (DWORD)(v >> 32); FileTimeToSystemTime(&ft, &t); memcpy(GP(out), &t, sizeof t);
    return 1;
}
int cvs2_net_rumble(uint32_t arg)                    /* the argument: whose pad. This PC's player holds its first one; 0: not here */
{
    if (s_fast || n_watch) return 0;
    if (n_on) { if (G32(arg) != (uint32_t)n_seat) return 0; G32(arg) = 0; }
    return 1;
}
static int has(int p, uint32_t f) { return n_inf[p][f % NIN] == f + 1; }
static void put(int p, uint32_t f, uint64_t v) { n_in[p][f % NIN] = v; n_inf[p][f % NIN] = f + 1; }
static uint32_t rnd(void) { static uint32_t s; if (!s) s = GetTickCount() | 1; s ^= s << 13; s ^= s >> 17; return s ^= s << 5; }
/* What two games compare before they play each other. CVS2_SYNC_ID (cmake/sync_id.cmake) is made from everything that decides
 * what a frame computes, so it is the same for Windows, Linux and Android built from one source. */
static uint32_t build_id(void)
{
#ifdef CVS2_SYNC_ID
    return CVS2_SYNC_ID;
#else
    const uint8_t *m = (const uint8_t *)GetModuleHandleA(NULL); const IMAGE_NT_HEADERS *h = (const IMAGE_NT_HEADERS *)(m + ((const IMAGE_DOS_HEADER *)m)->e_lfanew);
    return h->FileHeader.TimeDateStamp ^ h->OptionalHeader.SizeOfImage;
#endif
}
uint32_t cvs2_net_build_id(void) { return build_id(); }
static uint32_t flags(void) { extern int cvs2_unlock_on(void), cvs2_eo_rules_on(void); return (cvs2_unlock_on() ? 1u : 0) | (cvs2_eo_rules_on() ? 2u : 0); }

static void flush(void)                              /* packets held back by SIMLAG */
{
    DWORD t = GetTickCount(); int k = 0;
    for (int i = 0; i < n_qn; i++) if ((int32_t)(t - n_q[i].due) >= 0) sendto(n_sock, (const char *)&n_q[i].k, sizeof(Pkt), 0, (struct sockaddr *)&n_peer, sizeof n_peer); else n_q[k++] = n_q[i];
    n_qn = k;
}
static void send_(uint32_t type)
{
    static uint32_t seq; Pkt k; uint32_t f;
    if (!n_have) return;
    memset(&k, 0, sizeof k);
    k.magic = MAGIC; k.type = type; k.build = build_id(); k.flags = flags(); k.delay = (uint32_t)n_delay; k.frame = n_f; k.ack = n_conf;
    k.first = n_acked; if (n_next > k.first + 64) k.first = n_next - 64;
    for (f = k.first; f < n_next && has(n_seat, f); f++) k.in[f - k.first] = n_in[n_seat][f % NIN];
    k.count = f - k.first; k.hash_frame = n_hf[0][0]; k.hash = n_hv[0][0]; k.adv = (int32_t)(n_f - n_theirs); k.late = n_late; k.delay_now = n_delay;
    memcpy(k.config, n_config[n_seat], 8);
    k.ts = GetTickCount(); k.ts_echo = n_pts; k.hold = n_pts ? k.ts - n_pts_at : 0; k.seq = ++seq; k.clock = n_clock; k.match = l_match; k.can_redo = n_can_redo;
    if (n_loss && (int)(rnd() % 100) < n_loss) return;
    if (n_lag) { if (n_qn < 256) { n_q[n_qn].due = k.ts + (DWORD)n_lag + (n_jit ? rnd() % (uint32_t)n_jit : 0); n_q[n_qn++].k = k; } flush(); return; }
    sendto(n_sock, (const char *)&k, sizeof k, 0, (struct sockaddr *)&n_peer, sizeof n_peer);
}

/* The desync check: a hash of the state before every 60th frame, once both players' buttons up to it are known. Left out: what the
 * drawing, the sound and the loader write (docs/ROLLBACK.md), which a frame run again does not. */
static const struct { uint32_t lo, hi; } s_nohash[] = {
    { 0x338760, 0x338C60 }, { 0x339F60, 0x33A860 }, { 0x360060, 0x360460 }, { 0x560360, 0x560C60 }, { 0x562B60, 0x562E70 }, { 0x576360, 0x576FC0 },
    { 0x587C08, 0x587C20 },                          /* a clock in the game's own network menu (0x587398 + 0x870) */
    { 0x5B53C0, 0x5CD800 }, { 0x5DD3C0, 0x5DD4C0 }, { 0x646360, 0x6467E0 } };
static uint64_t state_hash(const uint8_t *b)
{
    uint64_t h = 0xCBF29CE484222325ull, w;
    for (size_t i = 0; i < NRG; i++) {
        uint32_t a = s_rg[i].lo;
        while (a < s_rg[i].hi) {
            uint32_t e = s_rg[i].hi; int in = 0;
            for (size_t k = 0; k < sizeof s_nohash / sizeof s_nohash[0]; k++) {
                if (a >= s_nohash[k].lo && a < s_nohash[k].hi) { in = 1; e = min(s_rg[i].hi, s_nohash[k].hi); break; }
                if (s_nohash[k].lo > a && s_nohash[k].lo < e) e = s_nohash[k].lo;
            }
            if (!in) for (uint32_t o = 0; o < e - a; o += 8) { w = 0; memcpy(&w, b + o, min(8u, e - a - o)); h = (h ^ w) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
            b += e - a; a = e;
        }
    }
    return h | 1;
}
static void hash_look(uint32_t f, uint64_t h, int who)               /* who: 0 this PC's, 1 the other's */
{
    if (n_hf[who][0] == f) return;
    memmove(n_hf[who] + 1, n_hf[who], 28); memmove(n_hv[who] + 1, n_hv[who], 56); n_hf[who][0] = f; n_hv[who][0] = h;
    for (int i = 0; i < 8; i++) if (n_hf[!who][i] == f) {
        if (n_hv[!who][i] == h) { c_same++; return; }
        if (c_diff++ < 5) {
            fprintf(stderr, "[NET] DESYNC: the state before frame %u differs\n", f);
            if (n_dir && n_keepf[f / 60 % 4] == f) {
                char n[MAX_PATH]; FILE *o; snprintf(n, sizeof n, "%s/state%d.%u", n_dir, n_seat, f);
                if ((o = fopen(n, "wb")) != NULL) { fwrite(n_keep[f / 60 % 4], 1, s_size, o); fclose(o); }
            }
        }
    }
}

/* The delay by itself, after MvC2's (its reasons are in mvc2_netplay.c): half the trip to the other PC each, at most 4 frames, more
 * only for what the other could not run again in time. The trip is what the inputs really take, as each PC tells the other how
 * late they come (what eight of ten frames of the last second stay within); before a fight there is only the ping. */
static void ping_take(uint32_t r)
{
    static DWORD last; uint32_t v[31], i, j, n; DWORD t = GetTickCount();
    if (t - last < 100) return;
    last = t; n_pings[n_npings++ % 31] = r; n = min(n_npings, 31); memcpy(v, n_pings, sizeof v);
    for (i = 1; i < n; i++) { uint32_t x = v[i]; for (j = i; j && v[j - 1] > x; j--) v[j] = v[j - 1]; v[j] = x; }
    n_ping = v[n / 2];
}
static void late_note(int late)
{
    static int8_t v[60]; static uint32_t n, last; int c[16] = { 0 }, i, k, sum = 0;
    if (n_f - last > 30) { n = 0; n_late = LATE_NONE; }
    last = n_f; v[n++ % 60] = (int8_t)min(max(late, -7), 8);
    if (n < 60 || n % 15) return;
    for (i = 0; i < 60; i++) c[v[i] + 7]++;
    for (k = 0; k < 15 && (sum += c[k]) < 48; k++) { }
    n_late = k - 7;
}
static int delay_for(int trip) { int d = min((trip + 1) / 2, 4); return min(max(max(d, trip - n_their_redo), 1), 8); }
static void auto_delay(int fight)                    /* once a frame */
{
    static uint32_t changed, lower; static int was; int trip, want;
    if (!n_auto || !n_rtt) return;
    if (!fight || !was || n_their_late == LATE_NONE) {
        if (fight && was) return;
        was = fight; want = delay_for((int)(n_ping / 2 + 8) / 17 + 1);
        if (n_npings >= 10) n_delay = want;
        changed = n_f; lower = 0; return;
    }
    if (n_f - changed < 75 + n_ping / 17) return;
    trip = n_delay + n_their_late;
    if (n_late != LATE_NONE) trip = (trip + n_their_delay + n_late + 1) / 2;       /* one game a little ahead of the other: out of it */
    want = delay_for(trip);
    if (want < n_delay) { if (!lower) lower = n_f; if (n_f - lower < 180) return; want = n_delay - 1; } else lower = 0;
    if (want == n_delay) return;
    fprintf(stderr, "[NET] delay %d -> %d at frame %u (ping %u ms, a trip of %d frames)\n", n_delay, want, n_f, n_ping, trip);
    n_delay = want; changed = n_f; lower = 0;
}

/* ---- getting connected through a lobby's room (src/cvs2_room.c; the server: lobby/cvs2_lobby.c, "UDP") ----
 *
 * After mvc2_pc/src/mvc2_netplay.c. A match's game tells the server its token and match from its netplay socket ("C2P1"); the server
 * answers "C2PE" with the other player's address and port as the internet sees them. The host sends "C2PP" there, which opens its own
 * router for the joiner, who says hello to the address the server gave first (right on a network, or with a forwarded port) and to that
 * one. Without a connection 2.5 s later the joiner says hello to the server too, which then passes the two players' packets on.
 * CVS2_NET_RELAY=1 (tests): only that way. */
static struct sockaddr_in l_srv, l_pub; static int l_on, l_have, l_relay_only, l_said; static char l_token[33]; static DWORD l_t0;
static int n_refused, n_relay;
static int same_addr(const struct sockaddr_in *a, const struct sockaddr_in *b) { return a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port; }
static void lob_init(void)
{
    extern int cvs2_room_match_info(char *server, size_t n, char *token, size_t tn, uint32_t *match);
    extern void cvs2_public_resolve(const char *addr, char *out, size_t n);
    char typed[256], srv[256], host[256], port[16] = "7500"; const char *c; struct addrinfo h, *r = NULL;
    if (!cvs2_room_match_info(typed, sizeof typed, l_token, sizeof l_token, &l_match)) return;
    cvs2_public_resolve(typed, srv, sizeof srv);
    c = strrchr(srv, ':');
    if (c && !strchr(c + 1, ']')) { snprintf(host, sizeof host, "%.*s", (int)(c - srv), srv); snprintf(port, sizeof port, "%s", c + 1); } else snprintf(host, sizeof host, "%s", srv);
    memset(&h, 0, sizeof h); h.ai_family = AF_INET; h.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, port, &h, &r) || !r) { fprintf(stderr, "[NET] the room's server is not found for help with connecting\n"); return; }
    memcpy(&l_srv, r->ai_addr, sizeof l_srv); freeaddrinfo(r); l_on = 1; l_t0 = GetTickCount();
    l_relay_only = getenv("CVS2_NET_RELAY") && atoi(getenv("CVS2_NET_RELAY"));
}
static void hello_to(const struct sockaddr_in *a) { struct sockaddr_in keep = n_peer; int had = n_have; n_peer = *a; n_have = 1; send_(P_HELLO); n_peer = keep; n_have = had; }
static void lob_tick(void)                           /* four times a second until the two are connected */
{
    char b[40];
    if (!l_on) return;
    memcpy(b, "C2P1", 4); memcpy(b + 4, l_token, 32); memcpy(b + 36, &l_match, 4); sendto(n_sock, b, sizeof b, 0, (struct sockaddr *)&l_srv, sizeof l_srv);
    if (n_host) { if (l_have && !l_relay_only) sendto(n_sock, "C2PP", 4, 0, (struct sockaddr *)&l_pub, sizeof l_pub); return; }
    if (l_have && !l_relay_only && !same_addr(&l_pub, &n_peer)) hello_to(&l_pub);
    if (l_relay_only || (l_have && GetTickCount() - l_t0 > 2500)) { if (!l_said++) fprintf(stderr, "[NET] no direct connection yet: also through the room's server\n"); hello_to(&l_srv); }
}
static int lob_packet(const char *b, int n, const struct sockaddr_in *from)
{
    if (!l_on || n < 10 || memcmp(b, "C2PE", 4) || !same_addr(from, &l_srv)) return 0;
    if (!l_have) l_t0 = GetTickCount();
    memset(&l_pub, 0, sizeof l_pub); l_pub.sin_family = AF_INET; memcpy(&l_pub.sin_addr, b + 4, 4); memcpy(&l_pub.sin_port, b + 8, 2); l_have = 1;
    return 1;
}

/* ---- how a fight goes: every 5 s of one, for the room's server and the log; and whether this PC keeps up ---- */
static double now_ms(void) { static LARGE_INTEGER q; LARGE_INTEGER t; if (!q.QuadPart) QueryPerformanceFrequency(&q); QueryPerformanceCounter(&t); return (double)t.QuadPart * 1000 / q.QuadPart; }
static struct { uint32_t frames, held, rb, rbf, again, slow_again, plain, slow_plain; int late_n, late_sum, late_max, delay_sum; double ms; } q_;
static volatile CvS2NetQuality q_out; static double q_last; static int q_again, q_held; static uint32_t q_ping_top, q_seq_top, q_seq_from, q_seq_got;
int cvs2_net_quality(CvS2NetQuality *q) { *q = q_out; return q->n; }
static void seq_note(uint32_t q) { if (!q_seq_top) q_seq_from = q - 1; if ((int32_t)(q - q_seq_top) > 0 || !q_seq_top) q_seq_top = q; q_seq_got++; }
static void redo_look(int again, int slow)           /* 40 frames that came after a rollback: more of them slow than of the others by a fifth, one frame less to run again (3 at least); three times hardly any, one more */
{
    static int a, as, p, ps, good; int sa, sp;
    if (again) { a++; as += slow; } else { p++; ps += slow; }
    if (a < 40) return;
    sa = 100 * as / a; sp = p ? 100 * ps / p : 0;
    if (sa > sp + 20) { good = 0; if (n_can_redo > 3) fprintf(stderr, "[NET] this PC is late after rollbacks (%d of %d): asking for %d frames at most\n", as, a, --n_can_redo); }
    else if (sa <= 5) { if (++good >= 3 && n_can_redo < 5) { n_can_redo++; good = 0; } } else good = 0;
    a = as = p = ps = 0;
}
static void quality_frame(int guessing, uint32_t back)
{
    double t = now_ms(); int late = (int)(n_f + 1 - n_conf);
    if (!guessing) { q_last = 0; return; }
    if (q_last > 0 && t - q_last < 1000) {
        int slow = t - q_last > 22.0; q_.ms += t - q_last; q_.frames++;
        if (q_held) { } else if (q_again) { q_.again++; q_.slow_again += slow; redo_look(1, slow); } else { q_.plain++; q_.slow_plain += slow; redo_look(0, slow); }
    }
    q_last = t; q_again = back != 0; q_held = 0; if (back) { q_.rb++; q_.rbf += back; }
    q_.late_n++; q_.late_sum += late; q_.delay_sum += n_delay; if (late > q_.late_max) q_.late_max = late;
    if (q_.frames >= 300) {
        CvS2NetQuality q; uint32_t sent = q_seq_top - q_seq_from; static int n; memset(&q, 0, sizeof q);
        q.ping = (int)n_ping; q.ping_top = (int)q_ping_top; q.loss = !sent || q_seq_got >= sent ? 0 : (int)((sent - q_seq_got) * 1000 / sent); q_seq_from = q_seq_top; q_seq_got = 0; q_ping_top = 0;
        q.delay10 = q_.delay_sum * 10 / q_.late_n; q.is_auto = n_auto; q.late10 = q_.late_sum * 10 / q_.late_n; q.late_top = q_.late_max;
        q.rollbacks = (int)q_.rb; q.redone = (int)q_.rbf; q.held = (int)q_.held; q.frames = (int)q_.frames; q.fps10 = (int)(q_.frames * 10000.0 / q_.ms);
        q.slow = q_.plain ? (int)(100 * q_.slow_plain / q_.plain) : 0; q.slow_redo = q_.again ? (int)(100 * q_.slow_again / q_.again) : 0; q.can_redo = n_can_redo; q.n = ++n; q_out = q;
        fprintf(stderr, "[NET] fight: %.1f fps, ping %d ms (most %d), lost %.1f%%, delay %.1f, their buttons %.1f frames late (most %d), %d rollbacks (%.1f frames), held %d, slow %d%% (after a rollback %d%%), can redo %d\n",
            q.fps10 / 10.0, q.ping, q.ping_top, q.loss / 10.0, q.delay10 / 10.0, q.late10 / 10.0, q.late_top, q.rollbacks, q.rollbacks ? (double)q.redone / q.rollbacks : 0.0, q.held, q.slow, q.slow_redo, q.can_redo);
        memset(&q_, 0, sizeof q_);
    }
}

static void poll_(void)
{
    Pkt k; struct sockaddr_in from; int fl, n, other = 1 - n_seat; uint32_t f;
    for (;;) {
        fl = sizeof from; n = recvfrom(n_sock, (char *)&k, sizeof k, 0, (struct sockaddr *)&from, &fl);
        if (n < 0) { if (WSAGetLastError() == WSAECONNRESET) continue; break; }          /* a packet of ours found no one there yet */
        if (lob_packet((const char *)&k, n, &from)) continue;
        if (n != (int)sizeof k || k.magic != MAGIC || k.count > 64) continue;
        if (n_up && (from.sin_addr.s_addr != n_peer.sin_addr.s_addr || from.sin_port != n_peer.sin_port)) continue;
        if (k.match != l_match) {                    /* the game of another match, from a moment ago */
            if (!n_up && n_refused != 3) { n_refused = 3; fprintf(stderr, "[NET] a game for match %u (this is %u): refused\n", k.match, l_match); }
            continue;
        }
        if (k.build != build_id() || k.flags != flags()) {
            static int told; if (!told++) fprintf(stderr, "[NET] the other PC has %s: refused\n", k.build != build_id() ? "a different build" : "the other setting for unlocking everything or for the fight rules");
            n_refused = k.build != build_id() ? 1 : 2; continue;
        }
        seq_note(k.seq); n_rx = GetTickCount();
        if (k.ts_echo) { uint32_t r = n_rx - k.ts_echo - k.hold; if (r < 5000) { n_rtt = n_rtt ? (n_rtt * 7 + r + 4) / 8 : r; ping_take(r); if (r > q_ping_top) q_ping_top = r; } }
        if ((int32_t)(k.ts - n_pts) > 0 || !n_pts) { n_pts = k.ts; n_pts_at = n_rx; }
        if (k.type == P_HELLO && n_host) { n_peer = from; n_have = 1; if (!n_up) { n_relay = l_on && same_addr(&from, &l_srv); fprintf(stderr, "[NET] player 2 is here%s\n", n_relay ? ", through the room's server" : ""); if (!n_seats) memcpy(n_config[1], k.config, 8); } n_up = 1; send_(P_WELCOME); continue; }
        if (k.type == P_WELCOME && !n_host) { if (!n_up) { n_peer = from; n_relay = l_on && same_addr(&from, &l_srv); fprintf(stderr, "[NET] connected to player 1%s\n", n_relay ? " through the room's server" : ""); n_clock = k.clock; if (!n_seats) memcpy(n_config[0], k.config, 8); } n_up = 1; continue; }
        if (k.type != P_INPUT || !n_up) continue;
        if (k.frame > n_theirs) n_theirs = k.frame;
        n_adv = k.adv; n_their_late = k.late; n_their_delay = k.delay_now; n_their_redo = min(max(k.can_redo, 3), 5); if (k.ack > n_acked) n_acked = k.ack;
        for (f = max(k.first, n_conf); f == n_conf && f < k.first + k.count; f++) {
            put(other, f, k.in[f - k.first]); n_conf = f + 1;
            if (f < n_f && n_used[f % NIN] != k.in[f - k.first] && f < n_back) n_back = f;
        }
        if (k.hash_frame) hash_look(k.hash_frame, k.hash, 1);
    }
}
static int may_guess(void);
static void hold(int ms)                             /* this frame does not run yet: until something comes, or for so long */
{
    fd_set r; struct timeval t = { 0, ms * 1000 }; FD_ZERO(&r); FD_SET(n_sock, &r);
    c_stall++; if (may_guess()) { q_.held++; q_held = 1; } flush(); select(0, &r, NULL, NULL, &t);
}

static uint32_t fuzz(void)                           /* a player who presses anything, a few frames at a time */
{
    static uint32_t s, left, v; static const uint32_t dir[8] = { 1, 2, 4, 8, 4, 8, 6, 10 };
    if (!s) s = n_fuzz * 2654435761u | 1;
    if (!left--) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; left = 2 + (s >> 8) % 14; v = dir[s & 7] | ((s >> 4 & 3) ? 0x10u << (s >> 16) % 8 : 0); }      /* bits 0-3 the directions, 4-11 the attacks, 14 and 15 back and start */
    return v;
}
static int fighting(void) { uint32_t s = G32(0x646640u); const uint8_t *b = s ? GP(s) : NULL; return b && b[0] == 2 && b[1] == 1 && b[2] == 2 && b[3] == 2 && (b[4] == 3 || b[4] == 4); }
static int may_guess(void) { return n_quiet >= 8 && fighting(); }

static void buttons_in(uint64_t b)                   /* this PC's, just read: they count from frame n_f + delay on */
{
    uint32_t d = (uint32_t)n_delay, f;
    if (!may_guess()) { uint32_t need = (n_rtt / 2 + 16) / 17 + 1; if (need > 8) need = 8; if (need > d) d = need; }      /* menus wait: so the buttons are there in time */
    { extern int cvs2_bot_net_pad(int side, uint32_t *out); uint32_t k; if (cvs2_bot_net_pad(n_seat, &k)) b = k; }     /* a server's bot */
    if (n_fuzz && fighting()) { uint32_t z = fuzz(); b = z | (uint64_t)(z * 2654435761u >> 16) << 32; }         /* sticks and triggers too */
    f = n_f + d;
    if (n_next <= f) { while (n_next < f) { put(n_seat, n_next, n_last); n_next++; } put(n_seat, f, b); n_next = f + 1; n_last = b; }
    else if (b != n_last) { put(n_seat, n_next++, b); n_last = b; }                                                      /* the delay is going down */
}
static void frame_buttons(uint32_t f)
{
    int o = 1 - n_seat; uint64_t v = has(o, f) ? n_in[o][f % NIN] : n_conf ? n_in[o][(n_conf - 1) % NIN] : 0;
    n_used[f % NIN] = n_cur[o] = v; n_cur[n_seat] = has(n_seat, f) ? n_in[n_seat][f % NIN] : 0;
}
/* A player's frame is 64 bits: the pad's 32 button bits (the sticks' four directions are in them), and how far each stick is pushed and
 * where to, and how hard the two triggers are pressed, in the steps the game itself tells apart (0x18BDC on). EO-ISM's moves are read
 * from those. In steps, a hand that trembles is not a new input, and nothing is run again for it. From bit 32: left stick 4 bits where
 * to (sixteenths from the right, counterclockwise) and 2 how far, right stick the same, left trigger 2, right trigger 2. */
static const int16_t s_far[4] = { 0, 0x38, 0x60, 0x7F }, s_press[4] = { 0x10, 0x30, 0x58, 0x7F };
static uint64_t stick_code(const uint8_t *e)         /* x, y, how far (to 0x7F), degrees */
{
    int16_t v[4]; int far_, to; memcpy(v, e, 8);
    far_ = v[2] < 0x20 ? 0 : v[2] < 0x4D ? 1 : v[2] < 0x70 ? 2 : 3; to = ((v[3] % 360 + 360 + 11) % 360) * 16 / 360;
    return far_ ? (uint64_t)(to | far_ << 4) : 0;
}
static void stick_put(uint8_t *e, uint32_t code)
{
    static const int cs[16] = { 1000, 924, 707, 383, 0, -383, -707, -924, -1000, -924, -707, -383, 0, 383, 707, 924 };
    int to = code & 15, m = s_far[code >> 4 & 3]; int16_t v[4] = { 0 }; float a = 0;
    if (m) { v[0] = (int16_t)(m * cs[to] / 1000); v[1] = (int16_t)(-m * cs[(to + 12) & 15] / 1000); v[2] = (int16_t)m; v[3] = (int16_t)(to * 45 / 2); a = (float)to * 0.39269908f; }
    memcpy(e, v, 8); memcpy(e + 8, &a, 4);
}
static uint64_t press_code(uint8_t v) { return v < 0x20 ? 0 : v < 0x40 ? 1 : v < 0x73 ? 2 : 3; }
static uint64_t pad_code(const uint8_t *e)
{
    uint32_t b; memcpy(&b, e + 8, 4);
    return b | stick_code(e + 0x1C) << 32 | stick_code(e + 0x28) << 38 | press_code(e[12 + 7]) << 44 | press_code(e[12 + 11]) << 46;
}
static void write_pads(uint32_t f)
{
    memset(GP(RAW_PADS), 0, RAW_SIZE);
    for (uint32_t i = 0; i < 2; i++) { G32(RAW_PADS + i * 0x34) = n_hdr; G32(RAW_PADS + i * 0x34 + 4) = f; G32(RAW_PADS + i * 0x34 + 8) = (uint32_t)n_cur[i];
        for (uint32_t k = 0; k < 16; k++) GP(RAW_PADS + i * 0x34 + 12)[k] = n_cur[i] >> k & 1 ? (uint8_t)(k == 7 ? s_press[n_cur[i] >> 44 & 3] : k == 11 ? s_press[n_cur[i] >> 46 & 3] : 0x7F) : 0;   /* how hard each is pressed */
        stick_put(GP(RAW_PADS + i * 0x34 + 0x1C), (uint32_t)(n_cur[i] >> 32) & 63); stick_put(GP(RAW_PADS + i * 0x34 + 0x28), (uint32_t)(n_cur[i] >> 38) & 63); }
}
static int n_hp; static void pause_rule(void), alone(void);
static void short_fight(void)                        /* before a frame runs, or runs again: from the state alone, so the same on both */
{
    uint32_t s = G32(0x646640u);
    if (n_hp && fighting() && GP(s)[4] == 4) for (uint32_t p = 0x5DD4C0u + 0x144; p <= 0x5DD4C0u + 0x5B4 + 0x144; p += 0x5B4) if ((int16_t)G16(p) > n_hp) G16(p) = (uint16_t)n_hp;
}
static void net_pads(void)
{
    if (n_take) { n_take = 0; buttons_in(GP(RAW_PADS)[0] == 1 ? pad_code(GP(RAW_PADS)) : 0); }
    write_pads(s_run);
}


/* ---- the match, and a pause in it, kept by frame (CvS2Match) ---- */
#define FIGHTER  0x5DD4C0u
#define FSTRIDE  0x5B4u
#define HP(p)    ((int16_t)G16(FIGHTER + (uint32_t)(p) * FSTRIDE + 0x144))
#define HPTOP(p) ((int16_t)G16(FIGHTER + (uint32_t)(p) * FSTRIDE + 0x148))
#define REC      0x5EE8A0u                           /* the game's own record of the match */
void cvs2_net_match(CvS2Match *m) { *m = s_m; }
int  cvs2_match_on(void) { return s_m.start && !s_m.end; }
void cvs2_net_match_start(void)
{
    memset(&s_m, 0, sizeof s_m); s_m.start = s_run + 1;
    for (int p = 0; p < 2; p++) { int n = (int8_t)GP(REC + 0xA)[p]; s_m.n[p] = (uint8_t)(n < 1 ? 1 : n > 3 ? 3 : n); memcpy(s_m.team[p], GP(REC + 0xC) + p * 3, 3); s_m.groove[p] = (int8_t)GP(REC + 0x18)[p]; }
}
void cvs2_net_match_end(void) { if (s_m.start && !s_m.end) { s_m.end = s_run + 1; s_m.winner = (int8_t)GP(REC + 0x12)[0]; } }
static void tally(void)                              /* after a frame has run, or run again */
{
    uint32_t s = G32(0x646640u); const uint8_t *b = s ? GP(s) : NULL; int in = b && b[0] == 2 && b[1] == 1 && b[2] == 2 && b[3] == 2 ? b[4] : 0, p;
    if (!s_m.start || s_m.end) return;
    if (s_m.phase == 4 && (in == 4 || in == 5)) for (p = 0; p < 2; p++) { int was = max(s_m.hp[p], 0), now = max(HP(p), 0); if (now < was) s_m.dmg[!p] += (uint32_t)(was - now); }
    if (s_m.phase == 4 && in == 5) {                 /* the round is over: a K.O., or the time */
        int a = max(HP(0), 0), c = max(HP(1), 0); s_m.ko = !a || !c;
        if (a <= c) s_m.lost[0]++;
        if (c <= a) s_m.lost[1]++;
    }
    if (in == 3 || in == 4 || in == 5) for (p = 0; p < 2; p++) { s_m.hp[p] = HP(p); s_m.top[p] = HPTOP(p); }
    s_m.phase = (uint8_t)in;
}

/* Start opens the game's pause menu (0x5DD460: 1 or 2, the player's; 0x5DD466 and 7: the menu closes when that player's is 0). In a
 * session it is theirs alone, for at most n_pause_secs. When it closes, the fight stands still for 3 seconds more, counted on every
 * screen: any other value in 0x5DD460 does that. EXIT, which would end the match for both, only closes the menu. */
#define PAUSE     0x5DD460u
#define PAUSE_CNT 0x40u
static int n_pause_secs = 30;
void cvs2_net_pause_limit(int secs) { n_pause_secs = min(max(secs, 5), 300); }
int cvs2_net_shared(void) { return cvs2_net_session() || n_watch; }

/* ---- the select screen as in a tournament ----
 *
 * Online there is nothing to answer that a tournament settles beforehand: the options are the factory's (both start from an empty save),
 * the handicap is none, and with the Dreamcast's rules the controls are AC-ISM, for the Dreamcast has no other (with Xbox EO rules each
 * chooses). A page nobody sees is left as the game leaves it when it is answered. The hooks are at the pages' beginnings
 * (scripts/patch_gen.py, tourney). They follow from the game's state and the match's rules, so all PCs of a match do the same. */
int cvs2_net_walking(void);
static int n_stage_auto;                             /* a direct match: the stage is Random each time, not asked */
#define SEL_PAGE 0x6468A4u                           /* the page each side is on */
int cvs2_tourney_page(uint32_t w, int page)          /* before a page's routine for a fighter; 1: answered. 0 the handicap, 1 the controls */
{
    extern int cvs2_dc_rules(void); uint8_t *f = GP(w); int side = f[0x52C] & 1;
    if (!cvs2_net_shared() || (page && !cvs2_dc_rules())) return 0;
    if (!page) { f[4] = 0; G16(w + 0x1C) = 0; G32(w + 0x9C) = 0; GP(G32(0x646640u) + 0x160u + side)[0] = 8; GP(0x6468A6u + side)[0] = 8; GP(SEL_PAGE + side)[0]++; }
    else { f[0x4FF] = 0; GP(0x646652u + side)[0] = 0; GP(0x646654u + side)[0] = 1; GP(SEL_PAGE + side)[0] = GP(0x315911u + GP(0x6468BFu)[0] * 2u)[0]; }
    return 1;
}
int cvs2_tourney_stage(void) { return n_stage_auto && cvs2_net_shared() && !cvs2_net_walking(); }
static void pause_rule(void)                         /* before a frame, its buttons in n_cur */
{
    uint8_t *z = GP(PAUSE), by; int mode = z[0];
    if (!cvs2_net_shared()) return;
    if (!s_m.start) { if (mode == PAUSE_CNT) z[0] = 0; s_m.pz = 0; return; }
    by = mode == 1 || mode == 2 ? (uint8_t)mode : 0;
    if (by) {
        if (s_m.pz != 1) { s_m.pz = 1; s_m.by = by; s_m.shut = 0; s_m.since = s_run; }
        n_cur[2 - by] = 0;                           /* the other player */
        if (z[0xC] == 2 || s_run - s_m.since >= (uint32_t)n_pause_secs * 60) s_m.shut = 1;
        if (s_m.shut) { z[0xC] = z[0xD] = 0; z[5 + by] = 0; n_cur[by - 1] = 0; }
    } else if (s_m.pz == 1 && !mode) { s_m.pz = 2; s_m.since = s_run; }
    if (s_m.pz == 2) {
        if (s_run - s_m.since < 180) { z[0] = PAUSE_CNT; n_cur[0] = n_cur[1] = 0; }
        else { z[0] = 0; s_m.pz = 0; }
    }
}
int cvs2_net_pause(int *by, int *secs)
{
    uint32_t past = s_run - s_m.since, all = s_m.pz == 1 ? (uint32_t)n_pause_secs * 60 : 180;
    if (!cvs2_net_shared() || !s_m.pz) return 0;
    *by = s_m.by - 1; *secs = past >= all ? 0 : (int)((all - past + 59) / 60);
    return s_m.pz;
}
static void before(void) { pause_rule(); short_fight(); }

/* ---- straight to Versus ----
 *
 * A room's match needs no menus: when the game is up, it goes to the team select of Versus as the menu's own code does (0x683DB),
 * with the match type and the stage given, and the stage's page is answered. Until then no pad counts. All of it follows from the
 * game's state, so every PC in the match, players and spectators, comes out of it at the same frame with the same state; no PC needs
 * another's buttons on the way.
 *
 * A direct match goes the same way, to a Ratio Match on a Random stage.
 *   CVS2_VERSUS=<type>[:<stage>]    0 Ratio, 1 3 on 3, 2 Single; stage as at 0x5EE1B0, 11 Random, -1 the players' choice; off: the menus */
#define STAGE 0x5EE1B0u
#define STAGE_ASKED 40u                              /* frames of the select screen until its first page takes a button */
#define STAGE_DONE  100u                             /* and until the next page is there */
#define START_FREE  10u                              /* frames without buttons after it, for the delay */
static uint32_t s_ran;
static int w_on, w_type, w_stage = 11, w_step, w_a, w_hold; static uint32_t w_n;
int  cvs2_net_walking(void) { return w_on; }
void cvs2_net_versus(int type, int stage) { w_on = 1; w_step = w_a = w_hold = 0; w_n = 0; w_type = type < 0 || type > 2 ? 0 : type; w_stage = stage < -1 || stage > 11 ? 11 : stage; }
/* The game's file loader (0x17F90) takes a step a frame and looks each time whether the file is there. A read takes as long as it
 * takes: so that it is not more frames on one PC than on another, a frame that would look waits first. In step 3 the file is read
 * (0x68C440: the handle, its state at + 1, 2 reading); in step 1 the music's stream is being opened. */
static void files_wait(void)
{
    DWORD t0 = GetTickCount(); static uint32_t n;
    for (;;) {
        int step = GP(0x5DD424u)[0]; uint32_t h = step == 3 ? G32(0x68C440u) : step == 1 ? G32(0x68C430u) : 0; uint8_t st = h ? GP(h)[1] : 0;
        if (!h || !(step == 3 ? st == 2 : st == 1 || st == 2 || st == 4)) return;
        if (GetTickCount() - t0 > 5000) { if (n++ < 5) fprintf(stderr, "[NET] a file is not read after 5 s (step %d)\n", step); return; }
        Sleep(1);
    }
}
/* The loader's step 0 stops the music and, in the game's own code, looks in the same frame whether it has stopped. Fast enough PCs always
 * got "not yet"; one that was held up in that frame (a slow disk) got "yes" and was a frame ahead of the other: DESYNC. So online the
 * frame ends there (scripts/patch_gen.py) and files_wait has the answer in the next. */
int cvs2_net_steady(void) { return n_on || n_watch; }
static int walk_pads(void)
{
    if (!w_on) return 0;
    n_cur[0] = w_a ? 0x10 : 0; n_cur[1] = 0; write_pads(s_run);
    return 1;
}
static int walk_top(void)                            /* before a frame; 1: on the way, 0: not, or just there */
{
#ifdef CVS2_NET_HOOKS
    uint32_t s = G32(0x646640u); uint8_t *b;
    if (!w_on) return 0;
    s_quick = 1; w_a = w_step == 2 && w_hold > 0; if (w_a) w_hold--;
    if (!s) return 1;
    b = GP(s);
    if (w_step == 0) {
        if (b[0] != 1 || GP(0x5DD424u)[0] || b[0x42]) { w_n = 0; return 1; }
        if (++w_n < 45) return 1;
        /* 0x56, 0x57: the character each chose before, none; else both start on it */
        b[0x2D] = 1; b[0x56] = b[0x57] = 0xFF; b[0x46] = 2; b[0x4E] = w_type == 1 ? 2 : w_type == 2 ? 1 : 0; b[0x3F] = 1; b[0x36] = 1; b[0x3E] = 0;
        g_esp -= 4; G32(g_esp) = 3; g_esp -= 4; G32(g_esp) = 0; CVS2_FN_GAME_ENTRANCE(); g_esp += 4;
        w_step = 1; w_n = 0; return 1;
    }
    if (b[0] != 2 || b[1] != 1 || b[2] != 1 || b[3] != 1 || GP(0x5DD424u)[0]) { w_n = 0; return 1; }
    G32(0x68C1E0u) = 0; G32(0x68C1E4u) = 1;              /* which pad each player has. The menu sets it; left at 0 and 0, pad 1 moves both players */
    w_n++;
    if (w_stage >= 0 && w_step == 1) {                   /* answered once: the game draws Random's stage then and loads it, which begins w_n again */
        if (w_n > 10 && w_n <= STAGE_ASKED) GP(STAGE)[0] = (uint8_t)w_stage;
        if (w_n >= STAGE_ASKED) { w_a = 1; w_step = 2; w_hold = 3; w_n = 0; }
        return 1;
    }
    if (w_n < (w_stage >= 0 ? STAGE_DONE - STAGE_ASKED : 20u)) return 1;
    w_on = s_quick = 0;
    l_start = (n_on || n_watch ? n_f : s_ran) + START_FREE;
    if (n_on) { for (uint32_t f = n_f; f < l_start; f++) { put(0, f, 0); put(1, f, 0); } n_conf = n_next = n_acked = l_start; n_last = 0; n_quiet = 0; }
    fprintf(stderr, "[NET] at the team select of Versus, type %d, stage %d, after %u frames\n", w_type, GP(STAGE)[0], l_start - START_FREE);
    { const uint8_t *o = GP(CVS2_SAVED); fprintf(stderr, "[NET] options: difficulty %d, time %d, damage %d, speed %d, rounds %d and %d\n", o[0], o[1], o[2], o[3], o[0x40], o[0x41]); }
#endif
    return 0;
}

static void hash_at(uint32_t f, const uint8_t *b)    /* the state before frame f */
{
    extern void cvs2_room_hash(uint32_t f, uint64_t h); uint64_t h = state_hash(b);
    if (n_on) { if (n_dir) { memcpy(n_keep[f / 60 % 4], b, s_size); n_keepf[f / 60 % 4] = f; } hash_look(f, h, 0); }
    cvs2_room_hash(f, h);
}

/* ---- watching a room's match ----
 *
 * The same game, fed with both players' buttons as the server passes them on, some seconds behind. It keeps two seconds in hand and
 * plays a little slower when that runs low and a little faster when there is too much, so it does not stop whenever a packet is late.
 * One who joins in the middle runs through what has been, without waiting for the screen, and in the fights without drawing. */
static uint64_t *v_in; static uint32_t v_n, v_cap; static int v_wait = 1, v_most;
#define V_KEEP 120u
int  cvs2_net_watching(void) { return n_watch; }
void cvs2_net_watch_info(uint32_t *frame, uint32_t *have) { *frame = n_f; *have = v_n; }
void cvs2_net_watch_feed(uint32_t first, uint32_t count, const uint8_t *d)
{
    if (first > v_n || first + count <= v_n) return;
    if (first + count > v_cap) {
        uint32_t cap = v_cap ? v_cap : 65536; uint64_t *n;
        while (cap < first + count) cap *= 2;
        if (!(n = (uint64_t *)realloc(v_in, (size_t)cap * 16))) return;
        v_in = n; v_cap = cap;
    }
    memcpy(v_in + (size_t)v_n * 2, d + (size_t)(v_n - first) * 16, (size_t)(first + count - v_n) * 16); v_n = first + count;
}
static void watch_one(void (*orig)(void), int hidden)
{
    int walk; files_wait(); walk = walk_top();
    if (n_f && n_f % 60 == 0) { state_copy(s_truth, 0); hash_at(n_f, s_truth); }
    if (!walk) { n_cur[0] = n_f < v_n ? v_in[(size_t)n_f * 2] : 0; n_cur[1] = n_f < v_n ? v_in[(size_t)n_f * 2 + 1] : 0; }
    s_run = n_f; s_polls = s_fighters = s_unsafe = 0; before();
    if (hidden) run_again(orig, n_f); else { sound_frame(n_f); orig(); }
    tally();
    n_quiet = s_unsafe || G16(0x5DD420u) != G16(0x5DD422u) || GP(0x5DD424u)[0] ? 0 : n_quiet + 1; n_f++;
}
static void watch_frame(void (*orig)(void))
{
    static uint32_t tick; static int catching = 1; static DWORD first; uint32_t left = v_n > n_f ? v_n - n_f : 0, runs = 1;
    if (!first) { first = 1; cvs2_buttons_loaded(); }
    if (w_on) { watch_one(orig, 0); return; }        /* needs no buttons yet */
    s_quick = 0;
    if (!left || (v_wait && left < V_KEEP)) { v_wait = 1; Sleep(4); return; }
    v_wait = 0; tick++;
    if (left > 600) catching = 1; else if (left <= 2 * V_KEEP) catching = 0;
    if (catching) { s_quick = 1; runs = may_guess() ? (uint32_t)v_most : 1; }
    else if (left < V_KEEP / 4) runs = tick % 4 ? 1 : 0;
    else if (left < V_KEEP / 2) runs = tick % 10 ? 1 : 0;
    else if (left > 3 * V_KEEP / 2 && may_guess()) runs = tick % 10 ? 1 : 2;
    if (!runs) { Sleep(15); return; }
    while (runs > 1 && n_f + 1 < v_n && may_guess()) { watch_one(orig, 1); runs--; }
    watch_one(orig, 0);
    if (n_f % 600 == 0) fprintf(stderr, "[NET] watching: frame %u of %u\n", n_f, v_n);
}

/* The host's part: every frame that cannot change any more, for the spectators (the room sends them in batches). */
static uint32_t u_next;
void cvs2_net_upload_now(void)
{
    extern int cvs2_room_streaming(void); extern void cvs2_room_upload(uint32_t first, const uint64_t *in, uint32_t count);
    uint32_t upto = min(min(n_f, n_conf), n_next), n; uint64_t b[2 * 64];
    if (!n_on || !n_host || w_on || !cvs2_room_streaming()) return;
    while (u_next < upto) {
        for (n = 0; n < 64 && u_next + n < upto; n++) {
            uint32_t f = u_next + n;
            if (f >= l_start && (!has(0, f) || !has(1, f))) { fprintf(stderr, "[NET] frame %u is gone before it was sent to the spectators\n", f); u_next = upto; return; }
            b[n * 2] = f < l_start ? 0 : n_in[0][f % NIN]; b[n * 2 + 1] = f < l_start ? 0 : n_in[1][f % NIN];
        }
        cvs2_room_upload(u_next, b, n); u_next += n;
    }
}

int cvs2_net_link(int *addr, int *refused, int *relay) { *addr = l_have; *refused = n_refused; *relay = n_relay; return n_up; }

static volatile int n_lost; int cvs2_net_lost(void) { return n_lost; }      /* the other PC went silent in a match (the room tells the server) */
static void alone(void) { n_on = 0; w_on = s_quick = 0; if (GP(PAUSE)[0] == PAUSE_CNT) GP(PAUSE)[0] = 0; s_m.pz = 0; }
static void net_frame(void (*orig)(void))
{
    uint32_t back = 0; int judge;
    uint32_t f; int o = 1 - n_seat; DWORD now; LARGE_INTEGER a, b, q;
    flush(); poll_(); now = GetTickCount();
    n_judge = 0;
    if (!n_up) { static DWORD last; if (now - last > 250) { last = now; if (!n_host && !l_relay_only) send_(P_HELLO); lob_tick(); }
        if (!l_match || !w_on || !n_seats) { hold(10); return; }     /* a room's match is on its way to the team select meanwhile */
    }
    {   /* a room's match that is decided and reported needs the other PC no more, once the room covers it or they are gone */
        extern int cvs2_room_match_done(void); int over = cvs2_room_match_done();
        if (over == 2 || (over && n_rx && now - n_rx > 500)) { fprintf(stderr, "[NET] the match is over: this game goes on by itself from frame %u\n", n_f); alone(); orig(); return; }
    }
    if (n_rx && now - n_rx > 15000) { fprintf(stderr, "[NET] nothing from the other PC for 15 s at frame %u: playing on alone\n", n_f); n_lost = 1; alone(); orig(); return; }
    { static int first; if (!first) { first = 1; cvs2_buttons_loaded(); } }     /* both players' Button Config, on both PCs */
    { LONG w = InterlockedExchange(&n_want, -2); if (w >= -1) { n_auto = w < 0; if (w >= 0) n_delay = w; fprintf(stderr, "[NET] delay from the menu: %s\n", w < 0 ? "automatic" : "fixed"); } }
    if (w_on) files_wait();
    if (w_on && getenv("CVS2_NET_WALKLOG")) {        /* a line a frame, for two PCs that do not arrive in the same one */
        uint32_t a = G32(0x68C430u), c = G32(0x68C440u), sc = G32(0x646640u); const uint8_t *b = sc ? GP(sc) : NULL;
        fprintf(stderr, "[WALK] %u load %d %04X %04X stream %d file %d count %d scene %02X%02X%02X%02X%02X\n", n_f, GP(0x5DD424u)[0], G16(0x5DD420u), G16(0x5DD422u), a ? GP(a)[1] : -1, c ? GP(c)[1] : -1,
                G16(0x5EE672u), b ? b[0] : 0, b ? b[1] : 0, b ? b[2] : 0, b ? b[3] : 0, b ? b[4] : 0);
    }
    if (walk_top()) {                                /* alike on both without a word between them; packets only to say this one is there */
        static DWORD sent;
        if (now - sent >= 100) { sent = now; send_(P_INPUT); }
        if (n_f == n_hnext) { n_hnext += 60; state_copy(s_truth, 0); hash_at(n_f, s_truth); }
        s_run = n_f; sound_frame(n_f); s_polls = 0; orig(); n_f++;
        return;
    }
    n_judge = 0; judge = n_back >= n_f;          /* a frame that waits for the other's buttons or a file says nothing about this PC: only one of a fight does */
    if (n_back < n_f) {                              /* a guess was wrong */
        uint32_t from = n_back, d = n_f - from; double ms;
        if (d >= RING - 1 || s_state_of[from % RING] != from + 1) { fprintf(stderr, "[NET] cannot go back from frame %u to %u\n", n_f, from); c_diff++; }
        else {
            QueryPerformanceCounter(&a);
            state_copy(s_state[from % RING], 1);
            for (f = from; f < n_f; f++) { if (f != from) state_keep(f, !has(o, f), n_hnext); frame_buttons(f); s_unsafe = 0; s_run = f; before(); run_again(orig, f); tally(); if (s_unsafe) c_unsafe++; }
            back = d;
            sounds_settle(from, n_f);
            QueryPerformanceCounter(&b); QueryPerformanceFrequency(&q); ms = (double)(b.QuadPart - a.QuadPart) * 1000 / q.QuadPart;
            c_rb++; c_rbf += d; if (d > c_deep) c_deep = d; c_ms += ms; if (ms > c_top) c_top = ms;
        }
    }
    n_back = ~0u;
    if (!has(o, n_f)) {                              /* wait for them: outside a fight, or as far ahead as this can go back */
        static DWORD sent;
        if (!may_guess() || n_f >= n_conf + (uint32_t)n_maxrb) { if (now - sent >= 8) { sent = now; send_(P_INPUT); } hold(4); return; }
    }
    {   /* the PC that is ahead lets a frame pass now and then */
        static uint32_t gave;
        if ((int32_t)(n_f - n_theirs) - n_adv >= 2 && n_f % 6 == 0 && gave != n_f) { gave = n_f; send_(P_INPUT); c_stall++; c_gave++; { extern int cvs2_frame_held; cvs2_frame_held = 1; } Sleep(15); return; }
    }
    files_wait();
    state_keep(n_f, !has(o, n_f), n_hnext);
    while (n_conf >= n_hnext && n_f >= n_hnext) {
        f = n_hnext; n_hnext += 60;
        if (s_state_of[f % RING] == f + 1) hash_at(f, s_state[f % RING]);
    }
    if (may_guess()) late_note((int)(n_f + 1 - n_conf));
    n_judge = judge && may_guess();
    quality_frame(may_guess(), back);
    auto_delay(may_guess());
    f = has(o, n_f); frame_buttons(n_f); n_take = 1;
    s_run = n_f; sound_frame(n_f); s_polls = s_fighters = s_unsafe = 0; before(); orig(); tally();
    if (!f && s_unsafe) c_unsafe++;                  /* a guessed frame made or freed a texture or asked for a file */
    n_quiet = s_unsafe || G16(0x5DD420u) != G16(0x5DD422u) || GP(0x5DD424u)[0] ? 0 : n_quiet + 1;
    if (n_take) { n_take = 0; buttons_in(n_last); }  /* no pad was read in it */
    n_f++; send_(P_INPUT); cvs2_net_upload_now();
    if (n_f % 600 == 0) sounds_report();
    if (n_f % 600 == 0) fprintf(stderr, "[NET] frame %u: %s, ping %u ms, delay %d, %u rollbacks (%u frames, deepest %u, %.2f ms each, longest %.2f), %u waits (%u to let the other catch up), %u checks the same, %u differ, %u unsafe, %u states kept\n",
        n_f, may_guess() ? "fight" : "lockstep", n_rtt, n_delay, c_rb, c_rbf, c_deep, c_rb ? c_ms / c_rb : 0.0, c_top, c_stall, c_gave, c_same, c_diff, c_unsafe, c_saved);
}

/* Both start from an empty save of their own for online play: options and progress come from the save, and a difference would put
 * the two games out of step from the first menu. The player's own save is not touched. */
static char n_own_save[MAX_PATH];
static void fresh_save(void)
{
    extern const char *cvs2_data_dir(void); char d[MAX_PATH + 2];
    memset(d, 0, sizeof d); snprintf(d, MAX_PATH, "%s\\online_save", cvs2_data_dir());
#ifndef _WIN32
    port_rmtree(d);
#else
    SHFILEOPSTRUCTA op; memset(&op, 0, sizeof op); op.wFunc = FO_DELETE; op.pFrom = d; op.fFlags = FOF_NO_UI;
    for (char *c = d; *c; c++) if (*c == '/') *c = '\\';
    if (GetFileAttributesA(d) != INVALID_FILE_ATTRIBUTES && SHFileOperationA(&op)) fprintf(stderr, "[NET] the last online save could not be emptied\n");
#endif
    { const char *own = getenv("RECOMP_SAVE_DIR"); snprintf(n_own_save, sizeof n_own_save, "%s", own ? own : ""); }
    CreateDirectoryA(d, NULL); _putenv_s("RECOMP_SAVE_DIR", d);
}

static void no_session(const char *why)              /* the player asked for one in the menu and gets a game alone: say so */
{
    fprintf(stderr, "[NET] %s\n", why);
    if (getenv("CVS2_NET_MENU")) MessageBoxA(NULL, why, "Capcom vs. SNK 2 EO - no online session", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
}
static void buffers(void) { for (int i = 0; i < 4; i++) n_keep[i] = (uint8_t *)VirtualAlloc(NULL, s_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); }
static void room_clock(void)                         /* for all in the room's match, the spectators too: they hear no host */
{
    SYSTEMTIME t = { 2026, 1, 4, 1, 12, 0, 0, 0 }; FILETIME ft; SystemTimeToFileTime(&t, &ft); n_clock = ((uint64_t)ft.dwHighDateTime << 32 | ft.dwLowDateTime) + (uint64_t)(l_match % 86400) * 10000000;
}
static void watch_init(uint32_t match)
{
    const char *e = getenv("CVS2_NET_WATCH_MAX"); v_most = e && atoi(e) > 0 ? atoi(e) : 8;
    l_match = match; room_clock(); fresh_save(); n_watch = 1; s_m.pz = 0;
    fprintf(stderr, "[NET] watching match %u\n", match);
}
void cvs2_net_seats(const uint8_t a[8], const uint8_t b[8]) { memcpy(n_config[0], a, 8); memcpy(n_config[1], b, 8); n_seats = 1; }
static void net_init(const char *v)
{
    WSADATA w; u_long nb = 1; struct sockaddr_in me; char host[256] = ""; unsigned port = 7100; const char *e, *c;
    if (!strncmp(v, "host", 4)) { n_host = 1; if (v[4] == ':') port = (unsigned)atoi(v + 5); }
    else if (!strncmp(v, "join:", 5)) { snprintf(host, sizeof host, "%s", v + 5); if ((c = strrchr(host, ':')) != NULL) { port = (unsigned)atoi(c + 1); host[c - host] = 0; } n_seat = 1; }
    else { fprintf(stderr, "[NET] CVS2_NET is host[:port] or join:<address>[:port]\n"); return; }
    { char d[16]; cvs2_ini_str("netplay", "delay", "auto", d, sizeof d); if (d[0] >= '0' && d[0] <= '9') { n_delay = min(atoi(d), 8); n_auto = 0; } }
    if ((e = getenv("CVS2_NET_DELAY")) != NULL) { n_delay = min(max(atoi(e), 0), 10); n_auto = 0; }
    if ((e = getenv("CVS2_NET_MAXRB")) != NULL) n_maxrb = min(max(atoi(e), 1), RING - 2);
    if ((e = getenv("CVS2_NET_SIMLAG")) != NULL) { n_lag = atoi(e); if ((c = strchr(e, ':')) != NULL) n_jit = atoi(c + 1); }
    if ((e = getenv("CVS2_NET_SIMLOSS")) != NULL) n_loss = atoi(e);
    if ((e = getenv("CVS2_NET_FUZZ")) != NULL) n_fuzz = (uint32_t)atoi(e);
    n_dir = getenv("CVS2_NET_DIR");
    WSAStartup(MAKEWORD(2, 2), &w); n_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP); ioctlsocket(n_sock, FIONBIO, &nb);
    memset(&me, 0, sizeof me); me.sin_family = AF_INET; me.sin_port = htons((u_short)(n_host ? port : 0));
    lob_init();
    if (bind(n_sock, (struct sockaddr *)&me, sizeof me) && (!l_match || (me.sin_port = 0, bind(n_sock, (struct sockaddr *)&me, sizeof me)))) { char m[96];       /* in a room any port will do: the server tells the joiner */ snprintf(m, sizeof m, "UDP port %u is in use by another program.", port); no_session(m); return; }
    if (!n_host) {
        struct addrinfo h, *r = NULL; char ps[16]; memset(&h, 0, sizeof h); h.ai_family = AF_INET; h.ai_socktype = SOCK_DGRAM; snprintf(ps, sizeof ps, "%u", port);
        if (getaddrinfo(host, ps, &h, &r) || !r) { char m[320]; snprintf(m, sizeof m, "There is no such address: %s", host); no_session(m); return; }
        memcpy(&n_peer, r->ai_addr, sizeof n_peer); freeaddrinfo(r); n_have = 1;
    }
    buffers();
    for (uint32_t f = 0; f < 10; f++) { put(0, f, 0); put(1, f, 0); }                    /* both start with nothing pressed */
    { SYSTEMTIME t; FILETIME ft; GetLocalTime(&t); SystemTimeToFileTime(&t, &ft); n_clock = (uint64_t)ft.dwHighDateTime << 32 | ft.dwLowDateTime; }
    if (l_match) room_clock();
    if (!n_seats) cvs2_buttons_mine(n_config[n_seat]);
    n_conf = n_next = 10; n_on = 1; fresh_save();
    n_session = 1; n_port = (int)port;
    fprintf(stderr, "[NET] player %d, %s UDP port %u, delay %d, back at most %d\n", n_seat + 1, n_host ? "waiting on" : "connecting to", port, n_delay, n_maxrb);
}

/* For the F1 menu and the settings. A session is this run's, also while it waits for the other PC. */
int  cvs2_net_session(void) { return n_session && n_on; }
int  cvs2_net_seat(void) { return cvs2_net_session() ? n_seat : -1; }
int  cvs2_net_config(int seat, uint8_t out[8]) { memcpy(out, n_config[seat & 1], 8); return n_up || n_watch || n_seats; }
int  cvs2_net_delay(void) { return n_delay; }
int  cvs2_net_delay_auto(void) { return n_auto; }
int  cvs2_net_ping(void) { return (int)n_rtt; }
int  cvs2_net_judge(void) { return n_on && n_up && n_judge; }
void cvs2_net_delay_set(int d) { InterlockedExchange(&n_want, d < 0 ? -1 : min(d, 10)); }                /* -1 automatic */
int  cvs2_net_waiting(void) { return !cvs2_net_session() || n_up || l_match ? 0 : n_host ? 1 : 2; }                  /* 1 as the host, 2 for the host */
extern volatile const wchar_t *xbox_fb_title_note;
void cvs2_net_title(const char *s)                   /* what the window's title says of the room; the bot's line goes over it */
{
    static wchar_t w[2][300]; static int k; k ^= 1; if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, w[k], 300)) w[k][299] = 0; xbox_fb_title_note = w[k];
}
void cvs2_net_status(char *out, size_t n)
{
    if (!cvs2_net_session()) snprintf(out, n, "No session");
    else if (!n_up) { if (n_host) snprintf(out, n, "Waiting for the other player on UDP port %d", n_port); else snprintf(out, n, "Looking for the host"); }
    else snprintf(out, n, "Player %d, ping %u ms", n_seat + 1, n_rtt);
}
void cvs2_net_env(const char *mode)                  /* for the game started next: CVS2_NET (NULL: none), and the player's own save again */
{
    _putenv_s("CVS2_NET", mode ? mode : ""); _putenv_s("CVS2_NET_MENU", mode ? "1" : "");
    if (n_session) _putenv_s("RECOMP_SAVE_DIR", n_own_save);
}

uint32_t cvs2_net_frame_now(void) { return n_on || n_watch ? n_f : s_ran; }
uint32_t cvs2_net_confirmed(void) { return n_on ? min(n_f, n_conf) : n_watch ? n_f : s_ran; }
uint32_t cvs2_net_frame_seen(void) { return *(volatile uint32_t *)&n_f + (n_on || n_watch ? 0 : *(volatile uint32_t *)&s_ran); }      /* any thread */
uint32_t cvs2_net_turns(void) { return *(volatile uint32_t *)&s_ran; }                        /* the main loop turns, whether a frame runs or it waits */
uint32_t cvs2_net_count(void) { return n_on || n_watch ? n_f : s_ran; }                 /* frames so far; online the same on both PCs */
void cvs2_net_frame(void (*orig)(void))
{
    { extern void cvs2_room_frame(void); cvs2_room_frame(); }
    cvs2_replay_top(); s_ran++;
    if (n_on) { net_frame(orig); return; }
    if (s_mode == SYNC) { sync_frame(orig); return; }
    cvs2_net_frame_top();
    if (n_watch) { watch_frame(orig); return; }
    if (w_on) files_wait();
    walk_top();
    short_fight();                                   /* tests: offline and in a replay the same */
    if (s_sync) sync_frame(orig); else { s_run = s_ran; orig(); tally(); }
}

void cvs2_net_init(void)
{
    const char *r = getenv("CVS2_NET_RECORD"), *p = getenv("CVS2_NET_PLAY"), *d = getenv("CVS2_NET_DUMP");
    const char *t = getenv("CVS2_NET"); int sync = getenv("CVS2_NET_SYNCTEST") ? atoi(getenv("CVS2_NET_SYNCTEST")) : 0;
    char arg[300]; uint32_t watch = 0; int i, room = 0;
    for (i = 1; i < __argc && !(t && *t); i++) {     /* --host [port], --join <address>[:port]; --lobby-watch from a room */
        const char *n = i + 1 < __argc ? __argv[i + 1] : "";
        if (!_stricmp(__argv[i], "--host")) { snprintf(arg, sizeof arg, n[0] >= '0' && n[0] <= '9' ? "host:%s" : "host", n); t = arg; }
        else if (!_stricmp(__argv[i], "--join") && *n) { snprintf(arg, sizeof arg, "join:%s", n); t = arg; }
        else if (!_stricmp(__argv[i], "--lobby")) room = 1;
        else if (!_stricmp(__argv[i], "--lobby-watch")) watch = (uint32_t)strtoul(n, NULL, 10);
    }
    if (t && *t) watch = 0;
    if ((t && *t) || watch) sync = 0;
    if (getenv("CVS2_NET_SNDLOG")) s_sndlog = fopen(getenv("CVS2_NET_SNDLOG"), "w");     /* for scripts/soundcheck.py */
    if (getenv("CVS2_NET_TESTHP")) n_hp = atoi(getenv("CVS2_NET_TESTHP"));
    { const char *v = getenv("CVS2_VERSUS"), *c; 
        if (v && *v >= '0' && *v <= '9') { c = strchr(v, ':'); cvs2_net_versus(atoi(v), c ? atoi(c + 1) : 11); }
        else if (!(v && *v) && t && *t && !room && !w_on) { cvs2_net_versus(0, 11); n_stage_auto = 1; }     /* a direct match: Ratio Match, as in tournaments (a room says its own) */
    }
    s_sync = sync > 0 && sync < RING - 1 ? sync : 0;
    if (s_sync || (t && *t) || watch) {
#ifdef CVS2_NET_HOOKS
        for (size_t i = 0; i < NRG; i++) s_size += s_rg[i].hi - s_rg[i].lo;
        s_size += CVS2_REPLAY_STATE + CVS2_MATCH_STATE;
        for (int i = 0; i <= RING; i++) *(i < RING ? &s_state[i] : &s_truth) = (uint8_t *)VirtualAlloc(NULL, s_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (t && *t) { net_init(t); return; }
        if (watch) { watch_init(watch); return; }
        if (!p) s_mode = SYNC;
        fprintf(stderr, "[NET] synctest: %d frames back, state %u KB\n", s_sync, s_size / 1024);
#endif
    }
    s_turbo = getenv("CVS2_NET_TURBO") && atoi(getenv("CVS2_NET_TURBO"));
    if (!r && !p) return;
#ifndef CVS2_NET_HOOKS
    fprintf(stderr, "[NET] USA only\n");
#else
    snprintf(s_name, sizeof s_name, "%s", r ? r : p); s_f = fopen(s_name, r ? "wb" : "rb");
    if (!s_f) { fprintf(stderr, "[NET] cannot open %s\n", s_name); return; }
    setvbuf(s_f, NULL, _IOFBF, 1 << 20); s_mode = r ? RECORD : PLAY;
    while (d && *d && s_ndump < 16) { s_dump[s_ndump++] = (uint32_t)strtoul(d, (char **)&d, 10); if (*d) d++; }
    fprintf(stderr, "[NET] %s %s\n", r ? "recording to" : "replaying", s_name);
#endif
}
