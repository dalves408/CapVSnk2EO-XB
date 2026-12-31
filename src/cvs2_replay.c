/* cvs2_replay.c - every match of Versus, here or against another PC, kept as a file, and played back.
 *
 * The game has its own replay: a record at 0x5EE8A0 with the settings of the match (teams, colours, order, ratio, grooves,
 * stage, the random numbers' seed) and the keys of both sides, and a Replay Mode that plays it. Its room for the keys is
 * fixed (a long match does not fit). So the game's record is kept for the settings, and beside it goes a track of ours,
 * without a limit: for every frame the game records, the two sides' switches just as the game had them (after Button Config),
 * their sticks and triggers, and the keys the bot pressed. When a replay plays, that track goes in after the game's own.
 *
 * All of it is at one place in a frame, sub_000AF070, which runs after the pads are read and not while the game is paused.
 * In a rollback a frame runs again: s_st goes back with the game's state (cvs2_replay_state), so the frame is written again
 * over its first version, and a match counts as over only when no frame of it can change any more.
 *
 * Each frame also has a check byte of the fighters and the random numbers. If a replay goes another way than the match did,
 * the log says from which frame on. */
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cvs2_settings.h"
#include "cvs2_region.h"
#include "cvs2_replay.h"
#include "cvs2_fighters.h"
#include "cvs2_net.h"

#ifndef CVS2_NET_HOOKS
int  cvs2_replay_can(void) { return 0; }
int  cvs2_replay_saving(void) { return 0; }
void cvs2_replay_saving_set(int on) { (void)on; }
int  cvs2_replay_list(ReplayInfo *o, int m) { (void)o; (void)m; return 0; }
int  cvs2_replay_play(const char *p) { (void)p; return 0; }
int  cvs2_replay_delete(const char *p) { (void)p; return 0; }
int  cvs2_replay_on(void) { return 0; }
int  cvs2_replay_serial(void) { return 0; }
void cvs2_replay_init(void) { }
void cvs2_replay_top(void) { }
void cvs2_replay_state(uint8_t *b, int load) { (void)b; (void)load; }
int  cvs2_replay_fighter(uint32_t w, int s, uint16_t *i) { (void)w; (void)s; (void)i; return 0; }
void cvs2_replay_bot(uint32_t w, int s, uint16_t i) { (void)w; (void)s; (void)i; }
void cvs2_replay_keys(uint32_t w, int s) { (void)w; (void)s; }
#else

#ifndef RECOMP_REGS_SLOT
extern __declspec(thread) uint32_t g_esp, g_eax;
#endif
#define G8(a)  (*(volatile uint8_t *)GP(a))
#define G16(a) (*(volatile uint16_t *)GP(a))
#define G32(a) (*(volatile uint32_t *)GP(a))
#define SYS       G32(CVS2_STATE)
#define SY_MODE   0x46                               /* 2 Versus, 7 Replay */
#define SY_REPLAY 0x4D                               /* 1 a replay plays, 2 a match is recorded, 3 between two rounds */
#define FILE_AT   0x5EE8A0u                          /* the game's record: 0x414 bytes of settings, then the keys */
#define FILE_KEYS 0x414u
#define FILE_SIZE 0x3978u
#define SWITCHES  0x5CDC40u                          /* both sides' switches: held, before, pressed, let go, repeat ... 0x14 each */
#define SWITCHES2 0x5EE660u                          /* the same before Button Config */
#define FIGHTER   0x5DD4C0u
#define STRIDE    0x5B4u
#define EO_BYTES  0x270u                             /* the sticks and triggers in a fighter, 5 bytes */
#define SEED      0x667E0Du
#define LOADING   0x5DD424u

#define MAXASK 3
typedef struct {
    uint8_t  sw[0x28], sw2[0x28], eo[2][5], bots;    /* bots: how often the bot was asked for keys this frame, bits 0-3 the one side and 4-7 the other */
    uint8_t  cpu[2], control[2], pad;
    uint16_t in[2][MAXASK];                          /* the game moves its fighters more than once in some frames (its speed setting) */
} Frame;                                             /* 108 bytes */

typedef struct {
    char       magic[8];                             /* "CVS2RPL" */
    uint32_t   version, head, frames, coded;         /* head: this struct's size; coded: bytes of the packed track */
    SYSTEMTIME when;
    char       region[8];
    int8_t     team[2][3], n[2], groove[2], winner;
    uint8_t    online, seat, bots, pad[2];
} Head;

enum { IDLE, REC, ENDED };
typedef struct { uint32_t phase, pos, bots, pad; } State;
static State s_st;
typedef char state_fits[sizeof(State) == CVS2_REPLAY_STATE ? 1 : -1];

static Frame *s_f; static uint8_t *s_ck; static uint32_t s_cap;              /* the match being recorded */
static Frame *p_f; static uint8_t *p_ck; static uint32_t p_n;                /* the one that plays */
static uint8_t p_file[FILE_SIZE];
static struct { uint32_t pos, diff, first; int on, bot[2], asked[2]; uint8_t cpu[2], control[2]; const Frame *now; } p;
static int s_saving = 1, s_step, s_wait; static volatile LONG s_want, s_serial;
static uint32_t s_count, s_ended;
static HANDLE s_writer;

int  cvs2_replay_can(void) { return 1; }
int  cvs2_replay_saving(void) { return s_saving; }
void cvs2_replay_saving_set(int on) { s_saving = on != 0; cvs2_ini_put("replay", "save", s_saving); }
int  cvs2_replay_on(void) { return s_want || s_step || p.on; }
int  cvs2_replay_serial(void) { return (int)s_serial; }
void cvs2_replay_state(uint8_t *b, int load) { if (load) memcpy(&s_st, b, sizeof s_st); else memcpy(b, &s_st, sizeof s_st); }

static const char *folder(void)
{
    static char d[MAX_PATH]; extern const char *cvs2_data_dir(void);
    if (!d[0]) { snprintf(d, sizeof d, "%s\\replays", cvs2_data_dir()); CreateDirectoryA(d, NULL); }
    return d;
}
static int teamsize(int n) { return n < 1 ? 1 : n > 3 ? 3 : n; }

/* ---- the frames ---- */

static uint8_t check(void)
{
    uint32_t h = G16(SEED) * 0x9E37u; int i;
    for (i = 0; i < 2; i++) { uint32_t w = FIGHTER + i * STRIDE; h = h * 31 + G16(w + F_HP); h = h * 31 + G16(w + F_X + 2); h = h * 31 + G16(w + F_Y + 2); h = h * 31 + G16(w + F_GAUGE); }
    return (uint8_t)(h ^ h >> 8 ^ h >> 16 ^ h >> 24);
}
static void frame_get(Frame *f)
{
    memset(f, 0, sizeof *f);
    memcpy(f->sw, GP(SWITCHES), 0x28); memcpy(f->sw2, GP(SWITCHES2), 0x28);
    for (int i = 0; i < 2; i++) memcpy(f->eo[i], GP(FIGHTER + i * STRIDE + EO_BYTES), 5);
}
static void frame_put(const Frame *f)
{
    memcpy(GP(SWITCHES), f->sw, 0x28); memcpy(GP(SWITCHES2), f->sw2, 0x28);
    for (int i = 0; i < 2; i++) memcpy(GP(FIGHTER + i * STRIDE + EO_BYTES), f->eo[i], 5);
}

/* CVS2_REPLAY_TRACE=<file>: a line for each frame recorded or played, and for each time the game asks for a fighter's keys */
static FILE *s_trace;
static void trace_frame(uint32_t n)
{
    fprintf(s_trace, "F %u %04X", n, G16(SEED));
    for (int i = 0; i < 2; i++) { uint32_t w = FIGHTER + i * STRIDE; fprintf(s_trace, " | %d %d %d g%d cpu%u ctl%u r%u.%u.%u sw%04X", (int16_t)G16(w + F_HP), (int16_t)G16(w + F_X + 2), (int16_t)G16(w + F_Y + 2), G16(w + F_GAUGE), G8(w + F_CPU), G8(w + F_CONTROL), G8(w + F_R0), G8(w + F_R1), G8(w + F_R2), G16(SWITCHES + i * 0x14)); }
    fputc('\n', s_trace);
}
void cvs2_replay_keys(uint32_t w, int side) { if (s_trace && (p.on || s_st.phase == REC)) fprintf(s_trace, "K %d %04X st%u\n", side, G16(G32(w + F_PAD)), G8(SYS + SY_REPLAY)); }

void cvs2_replay_main(void (*orig)(void))
{
    uint32_t s = SYS; int st = G8(s + SY_REPLAY);
    p.now = NULL; p.asked[0] = p.asked[1] = 0;
    orig();
    if (s_st.phase == REC && st == 2) {
        if (s_st.pos >= s_cap) {
            uint32_t n = s_cap ? s_cap * 2 : 1 << 15; void *a = realloc(s_f, n * sizeof(Frame)), *b;
            if (a) s_f = (Frame *)a;
            b = realloc(s_ck, n); if (b) s_ck = (uint8_t *)b;
            if (!a || !b) { s_st.phase = IDLE; return; }
            s_cap = n;
        }
        s_ck[s_st.pos] = check(); frame_get(&s_f[s_st.pos++]);
        if (s_trace) trace_frame(s_st.pos - 1);
    } else if (p.on && st == 1 && p.pos < p_n) {
        if (p_ck[p.pos] != check() && !p.diff++) { p.first = p.pos; fprintf(stderr, "[REPLAY] goes another way than the match from frame %u of %u\n", p.pos, p_n); }
        p.now = &p_f[p.pos++]; frame_put(p.now);
        if (s_trace) trace_frame(p.pos - 1);
    }
}
void cvs2_replay_start(void (*orig)(void))           /* the match is set up, the first round begins */
{
    orig();
    cvs2_net_match_start();
    if (G8(SYS + SY_REPLAY) != 2) return;
    s_st.phase = s_saving ? REC : IDLE; s_st.pos = s_st.bots = 0;
}
void cvs2_replay_end(void (*orig)(void))             /* the match has a winner, or is a draw */
{
    int on = G8(SYS + SY_REPLAY) != 0;
    orig();
    cvs2_net_match_end();
    if (on && s_st.phase == REC) s_st.phase = ENDED;
}
static void played(void) { if (p.on) { fprintf(stderr, "[REPLAY] over after %u of %u frames, %u differ\n", p.pos, p_n, p.diff); p.on = 0; } }
void cvs2_replay_stop(void (*orig)(void))            /* left before its end; also when a replay is over, and in the main menu */
{
    orig(); if (s_st.phase == REC) s_st.phase = IDLE;
    played();
}
void cvs2_replay_begin(void (*orig)(void))           /* a replay's first round begins; again if it is watched again */
{
    orig(); played();
    if (!p_n || memcmp(GP(FILE_AT + FILE_KEYS), p_file + FILE_KEYS, FILE_SIZE - FILE_KEYS)) return;        /* one from the game's own files */
    memset(&p, 0, sizeof p); p.on = 1;
    fprintf(stderr, "[REPLAY] playing %u frames\n", p_n);
}
void cvs2_replay_status(void (*orig)(void)) { orig(); if (p.on) g_eax = p.pos >= p_n ? ~0u : 0; }         /* -1: no keys are left */

/* the bot puts its keys in where the game asks for a fighter's, after the pads */
void cvs2_replay_bot(uint32_t w, int side, uint16_t in)
{
    Frame *f; int n;
    if (s_st.phase != REC || !s_st.pos || G8(SYS + SY_REPLAY) != 2) return;
    f = &s_f[s_st.pos - 1]; n = f->bots >> side * 4 & 15; if (n == MAXASK) return;
    f->bots += 1 << side * 4; f->in[side][n] = in; f->cpu[side] = G8(w + F_CPU); f->control[side] = G8(w + F_CONTROL);
    s_st.bots |= 1u << side;
}
int cvs2_replay_fighter(uint32_t w, int side, uint16_t *in)
{
    int n;
    if (!p.on) return 0;
    if (!p.now || !(n = p.now->bots >> side * 4 & 15)) {
        if (p.now && p.bot[side]) { p.bot[side] = 0; G8(w + F_CPU) = p.cpu[side]; G8(w + F_CONTROL) = p.control[side]; }
        return 0;
    }
    if (!p.bot[side]) { p.bot[side] = 1; p.cpu[side] = G8(w + F_CPU); p.control[side] = G8(w + F_CONTROL); }
    *in = p.now->in[side][min(p.asked[side], min(n, MAXASK) - 1)]; p.asked[side]++; G8(w + F_CPU) = p.now->cpu[side]; G8(w + F_CONTROL) = p.now->control[side];
    return 1;
}

/* ---- the files: Head, the game's record, the check bytes, the frames (what changed since the one before) ---- */

typedef struct { Head h; uint8_t file[FILE_SIZE]; Frame *f; uint8_t *ck; } Job;

static DWORD WINAPI write_file(void *arg)
{
    Job *j = (Job *)arg; Frame last; uint32_t i, k, n = 0; char path[MAX_PATH], tmp[MAX_PATH + 8]; FILE *o; int ok, t;
    uint8_t *b = (uint8_t *)malloc((size_t)j->h.frames * (1 + 2 * sizeof(Frame)) + 1);
    if (b) {
        memset(&last, 0, sizeof last);
        for (i = 0; i < j->h.frames; i++) {
            const uint8_t *x = (const uint8_t *)&j->f[i], *y = (const uint8_t *)&last; uint32_t at = n++;
            for (k = 0; k < sizeof(Frame); k++) if (x[k] != y[k]) { b[n++] = (uint8_t)k; b[n++] = x[k]; }
            b[at] = (uint8_t)((n - at - 1) / 2); last = j->f[i];
        }
        j->h.coded = n;
        for (t = 0; ; t++) {
            snprintf(path, sizeof path, "%s\\%04d-%02d-%02d %02d.%02d.%02d%s.cvr", folder(), j->h.when.wYear, j->h.when.wMonth, j->h.when.wDay, j->h.when.wHour, j->h.when.wMinute, j->h.when.wSecond, t ? "b" : "");
            if (t || GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) break;
        }
        snprintf(tmp, sizeof tmp, "%s.part", path);
        if ((o = fopen(tmp, "wb")) != NULL) {
            ok = fwrite(&j->h, sizeof j->h, 1, o) == 1 && fwrite(j->file, FILE_SIZE, 1, o) == 1 && fwrite(j->ck, 1, j->h.frames, o) == j->h.frames && fwrite(b, 1, n, o) == n;
            ok = !fclose(o) && ok && MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING);
            if (!ok) DeleteFileA(tmp);
        } else ok = 0;
        if (ok) { InterlockedIncrement(&s_serial); fprintf(stderr, "[REPLAY] saved %u frames, %u KB: %s\n", j->h.frames, (unsigned)(sizeof j->h + FILE_SIZE + j->h.frames + n) / 1024, path); }
        else fprintf(stderr, "[REPLAY] could not write %s\n", path);
        free(b);
    }
    free(j->f); free(j->ck); free(j);
    return 0;
}

static void save(void)
{
    extern int cvs2_net_session(void), cvs2_net_seat(void);
    Job *j = (Job *)calloc(1, sizeof *j); int i, k;
    if (!j) return;
    memcpy(j->h.magic, "CVS2RPL", 8); j->h.version = 1; j->h.head = sizeof(Head); j->h.frames = s_st.pos; GetLocalTime(&j->h.when);
    strncpy(j->h.region, CVS2_REGION_NAME, 7);
    memcpy(j->file, GP(FILE_AT), FILE_SIZE);
    for (i = 0; i < 2; i++) {
        j->h.n[i] = (int8_t)teamsize(j->file[0xA + i]); j->h.groove[i] = (int8_t)j->file[0x18 + i];
        for (k = 0; k < 3; k++) j->h.team[i][k] = (int8_t)j->file[0xC + i * 3 + k];
    }
    j->h.winner = (int8_t)j->file[0x12]; j->h.online = (uint8_t)cvs2_net_session(); j->h.seat = (uint8_t)(j->h.online ? cvs2_net_seat() : 0); j->h.bots = (uint8_t)s_st.bots;
    { extern int cvs2_dc_rules(void); j->h.pad[0] = cvs2_dc_rules() ? 1 : 2; }       /* the fight rules; 0, a file from before there was a choice: EO */
    j->f = (Frame *)malloc((size_t)s_st.pos * sizeof(Frame) + 1); j->ck = (uint8_t *)malloc(s_st.pos + 1);
    if (!j->f || !j->ck) { free(j->f); free(j->ck); free(j); return; }
    memcpy(j->f, s_f, (size_t)s_st.pos * sizeof(Frame)); memcpy(j->ck, s_ck, s_st.pos);
    if (s_writer) CloseHandle(s_writer);
    s_writer = CreateThread(NULL, 0, write_file, j, 0, NULL);
    if (!s_writer) write_file(j);
}

/* A file can come from someone else: nothing in it is used before it is checked. */
static int head_ok(const Head *h)
{
    int i, k;
    if (memcmp(h->magic, "CVS2RPL", 8) || h->version != 1 || h->head != sizeof(Head) || strncmp(h->region, CVS2_REGION_NAME, 8)) return 0;
    if (!h->frames || h->frames > 60 * 60 * 60 * 2 || h->coded < h->frames || h->coded / (1 + 2 * sizeof(Frame)) > h->frames) return 0;
    for (i = 0; i < 2; i++) {
        if (h->n[i] < 1 || h->n[i] > 3 || h->groove[i] < 0 || h->groove[i] > 7) return 0;
        for (k = 0; k < h->n[i]; k++) if (h->team[i][k] < 0 || h->team[i][k] >= 48) return 0;
    }
    return 1;
}
static int file_ok(const Head *h, const uint8_t *f)  /* the game's record says the same, and its keys start inside it */
{
    int i, k;
    for (i = 0; i < 2; i++) {
        if (teamsize(f[0xA + i]) != h->n[i] || (int8_t)f[0x18 + i] != h->groove[i]) return 0;
        for (k = 0; k < 3; k++) if ((int8_t)f[0xC + i * 3 + k] != h->team[i][k]) return 0;
        for (k = 0; k < 4; k++) if (*(const uint16_t *)(f + FILE_KEYS + i * 0x1AB2 + k * 2) >= 0x1AB2 && f[0x3F4 + i] == 0) return 0;
    }
    return 1;
}
static int p_dc;                                       /* the loaded file was fought by the Dreamcast's rules */
static int load(const char *path)
{
    Head h; FILE *i = fopen(path, "rb"); Frame *f = NULL, last; uint8_t *ck = NULL, *b = NULL; static uint8_t file[FILE_SIZE]; uint32_t n, at = 0, k, c; int ok = 0;
    if (!i) return 0;
    if (fread(&h, sizeof h, 1, i) == 1 && head_ok(&h) && fread(file, FILE_SIZE, 1, i) == 1 && file_ok(&h, file)
        && (f = (Frame *)malloc((size_t)h.frames * sizeof(Frame))) && (ck = (uint8_t *)malloc(h.frames)) && (b = (uint8_t *)malloc(h.coded))
        && fread(ck, 1, h.frames, i) == h.frames && fread(b, 1, h.coded, i) == h.coded) {
        memset(&last, 0, sizeof last);
        for (n = 0; n < h.frames && at < h.coded; n++) {
            c = b[at++];
            if (at + 2 * c > h.coded) break;
            for (k = 0; k < c; k++, at += 2) if (b[at] < sizeof(Frame)) ((uint8_t *)&last)[b[at]] = b[at + 1];
            f[n] = last;
        }
        ok = n == h.frames;
    }
    fclose(i); free(b);
    if (!ok) { free(f); free(ck); return 0; }
    free(p_f); free(p_ck); p_f = f; p_ck = ck; p_n = h.frames; p_dc = h.pad[0] == 1; memcpy(p_file, file, FILE_SIZE); p.on = 0; p.now = NULL;
    return 1;
}

static int by_name(const void *a, const void *b) { return strcmp(((const ReplayInfo *)b)->path, ((const ReplayInfo *)a)->path); }
int cvs2_replay_list(ReplayInfo *out, int max)       /* the names begin with the date, so theirs is the order */
{
    WIN32_FIND_DATAA d; char q[MAX_PATH + 8]; HANDLE h; ReplayInfo *all = NULL; int n = 0, cap = 0, i, m = 0;
    snprintf(q, sizeof q, "%s\\*.cvr", folder());
    if ((h = FindFirstFileA(q, &d)) == INVALID_HANDLE_VALUE) return 0;
    do {
        if (n == cap) { ReplayInfo *t = (ReplayInfo *)realloc(all, (cap = cap ? cap * 2 : 64) * sizeof *all); if (!t) break; all = t; }
        memset(&all[n], 0, sizeof *all); snprintf(all[n++].path, MAX_PATH, "%s\\%s", folder(), d.cFileName);
    } while (FindNextFileA(h, &d));
    FindClose(h);
    qsort(all, n, sizeof *all, by_name);
    for (i = 0; i < n && m < max; i++) {
        Head hd; FILE *f = fopen(all[i].path, "rb"); int ok = f && fread(&hd, sizeof hd, 1, f) == 1 && head_ok(&hd) && !fseek(f, 0, SEEK_END) && (uint32_t)ftell(f) == sizeof hd + FILE_SIZE + hd.frames + hd.coded;
        if (f) fclose(f);
        if (!ok) continue;
        out[m] = all[i]; out[m].when = hd.when; out[m].frames = hd.frames; memcpy(out[m].team, hd.team, 6); memcpy(out[m].n, hd.n, 2); memcpy(out[m].groove, hd.groove, 2);
        out[m].winner = hd.winner; out[m].online = hd.online; out[m].seat = hd.seat & 1; out[m].bots = hd.bots; m++;
    }
    free(all);
    return m;
}
int cvs2_replay_delete(const char *path)
{
    size_t n = strlen(folder());
    if (strncmp(path, folder(), n) || strlen(path) >= MAX_PATH) return 0;
#ifndef _WIN32
    if (!DeleteFileA(path)) return 0;
#else
    char d[MAX_PATH + 2]; SHFILEOPSTRUCTA op; memset(d, 0, sizeof d); strcpy(d, path); memset(&op, 0, sizeof op);   /* to the recycle bin */
    op.wFunc = FO_DELETE; op.pFrom = d; op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    if (SHFileOperationA(&op) || op.fAnyOperationsAborted) return 0;
#endif
    InterlockedIncrement(&s_serial);
    return 1;
}

/* ---- starting one: back to the title if a game is on, then what the game's own Replay Mode does with a file it loaded ---- */

static char s_path[MAX_PATH];
extern void cvs2_rules_replay(int dc); static int s_ruled;
int cvs2_replay_play(const char *path)
{
    extern int cvs2_net_session(void); Head h; FILE *f; int ok;
    if (cvs2_net_session() || s_want) return 0;
    if (!(f = fopen(path, "rb"))) return 0;
    ok = fread(&h, sizeof h, 1, f) == 1 && head_ok(&h); fclose(f);
    if (!ok) return 0;
    snprintf(s_path, sizeof s_path, "%s", path);
    InterlockedExchange(&s_want, 1);
    return 1;
}
static void call(void (*fn)(void), uint32_t arg)     /* one of the game's functions, cdecl with one word */
{
    g_esp -= 4; G32(g_esp) = arg; g_esp -= 4; G32(g_esp) = 0; fn(); g_esp += 4;
}
static void begin(void)
{
    uint32_t s = SYS;
    if (s_step == 1) {                               /* not before the game has come as far as its title once */
        if (!s || !G8(s)) return;
        if (G8(s) != 1) { if (G8(s + 0x42)) return; fprintf(stderr, "[REPLAY] back to the title first\n"); s_st.phase = IDLE; played(); call(CVS2_FN_SOFT_RESET, 1); }   /* 1: without starting the console again */
        s_step = 2; s_wait = 45;
    } else if (s_step == 2) {
        if (G8(s) != 1 || G8(LOADING) || G8(s + 0x42)) return;
        if (--s_wait > 0) return;
        s_step = 0;
        memcpy(GP(FILE_AT), p_file, FILE_SIZE);
        G8(s + 0x2D) = 3;                                /* the pads the screen at the end listens to: both (the title sets one side at Start) */
        G8(s + SY_MODE) = 7; G8(s + 0x3F) = 1; G8(s + 0x36) = 1; G8(s + 0x3E) = 0;
        call(CVS2_FN_GAME_ENTRANCE, 3);
    }
}
void cvs2_replay_top(void)
{
    extern uint32_t cvs2_net_count(void); uint32_t c = cvs2_net_count();
    if (c != s_count) {
        s_count = c;
        if (s_st.phase != ENDED) s_ended = c;
        else if (c - s_ended > 40) { save(); s_st.phase = IDLE; }        /* further back no rollback goes */
    }
    if (InterlockedExchange(&s_want, 0)) { if (load(s_path)) { s_step = 1; s_ruled = 1; cvs2_rules_replay(p_dc); } else fprintf(stderr, "[REPLAY] not a good file: %s\n", s_path); }
    if (s_step) begin();
    else if (s_ruled && SYS && G8(SYS + SY_MODE) != 7) { s_ruled = 0; cvs2_rules_replay(-1); }
}
void cvs2_replay_init(void)
{
    const char *e = getenv("CVS2_REPLAY"), *tr = getenv("CVS2_REPLAY_TRACE");
    if (tr && *tr) s_trace = fopen(tr, "w");
    s_saving = cvs2_ini_int("replay", "save", 1) != 0;
    if (e && *e && !cvs2_replay_play(e)) fprintf(stderr, "[REPLAY] not a replay of this game: %s\n", e);
}
#endif
