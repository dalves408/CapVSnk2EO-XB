/* The game's wait for the screen at the end of each frame (USA 0x2A656).
 *
 * It clears the vblank event and waits for the next one, so a frame done a moment after a vblank stands still for all of
 * the following period as well: 33 ms instead of 17, seen as a hitch. Here a vblank that came while the frame was still
 * being made counts as the one waited for, and the frame goes on at once; the next one is on time again. Never more than
 * one: nothing is caught up on, and a frame that was on time waits as before.
 *   CVS2_FRAME_WAIT=game  the game's wait only
 *   CVS2_FRAME_LOG=1      [FRAME] a line for each late one, and what the frames took every 1800. "ran" is how long this thread
 *                         was on a processor, "others" all the port's other threads together, "faults" pages Windows had to map */
#include <stddef.h>
#include "cvs2_region.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <psapi.h>
#include <intrin.h>
extern uint32_t xbox_VblankCount(void);
extern volatile LONGLONG g_xbox_vblank_qpc;         /* when the last one came */

extern unsigned long long g_kick_wait_ticks, g_kick_wait_max, g_kick_wake_ticks, g_pb_scan_ticks; extern unsigned g_kick_waits, g_pb_scan_segs;
extern volatile LONGLONG g_nv2a_sleep_ticks, g_nv2a_sleep_max; extern volatile LONG g_nv2a_sleeps;
static struct { unsigned long long kick, scan, wake; LONGLONG sleep; unsigned kicks, segs; LONG sleeps; } s_w;   /* the waits between the game and the drawing */
static void waits_log(int print, double f)
{
    if (print) fprintf(stderr, "[FRAME]   waited for the drawing %.1f ms in %u (longest %.1f; %.1f of it after the answer had come); it drew %.1f ms in %u pieces, slept %.1f ms in %ld (longest %.1f)\n",
        (g_kick_wait_ticks - s_w.kick) / f, g_kick_waits - s_w.kicks, g_kick_wait_max / f, (g_kick_wake_ticks - s_w.wake) / f, (g_pb_scan_ticks - s_w.scan) / f, g_pb_scan_segs - s_w.segs,
        (g_nv2a_sleep_ticks - s_w.sleep) / f, g_nv2a_sleeps - s_w.sleeps, g_nv2a_sleep_max / f);
    s_w.kick = g_kick_wait_ticks; s_w.kicks = g_kick_waits; s_w.scan = g_pb_scan_ticks; s_w.segs = g_pb_scan_segs; s_w.sleep = g_nv2a_sleep_ticks; s_w.sleeps = g_nv2a_sleeps;
    s_w.wake = g_kick_wake_ticks; g_kick_wait_max = 0; g_nv2a_sleep_max = 0;
}
static struct { uint64_t tsc, me, all; DWORD pf; } s_u;   /* use of the processor when the frame began */
static void usage(double *ms_me, double *ms_all, unsigned *pf, double wall)
{
#ifndef _WIN32
    if (ms_me) { *ms_me = *ms_all = 0; *pf = 0; }
    (void)wall; (void)s_u;
#else
    ULONG64 me = 0, all = 0; uint64_t t = __rdtsc(); PROCESS_MEMORY_COUNTERS m = { sizeof m };
    QueryThreadCycleTime(GetCurrentThread(), &me); QueryProcessCycleTime(GetCurrentProcess(), &all); GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof m);
    if (ms_me && t > s_u.tsc) {
        double k = wall / (double)(t - s_u.tsc);
        *ms_me = (double)(me - s_u.me) * k; *ms_all = (double)(all - s_u.all) * k; *pf = m.PageFaultCount - s_u.pf;
    }
    s_u.tsc = t; s_u.me = me; s_u.all = all; s_u.pf = m.PageFaultCount;
#endif
}

extern ptrdiff_t g_xbox_mem_offset;
int cvs2_frame_held;                                 /* netplay let a frame pass on purpose, or the menu paused the game: that time is not to be caught up on */
int cvs2_frame_wait(void (*orig)(void))              /* 1: not waited, the caller takes its return address off the stack */
{
    static int mode = -1, log; static LARGE_INTEGER f, back; static uint32_t seen, n, late, hist[9];
    LARGE_INTEGER t; uint32_t v = xbox_VblankCount(); int skip = 0; double ms, ago;
    if (mode < 0) {
        const char *e = getenv("CVS2_FRAME_WAIT"); mode = !(e && !strcmp(e, "game")); log = getenv("CVS2_FRAME_LOG") != NULL;
        QueryPerformanceFrequency(&f); seen = v; QueryPerformanceCounter(&back);
    }
    QueryPerformanceCounter(&t);
    ms = (double)(t.QuadPart - back.QuadPart) * 1000 / f.QuadPart; ago = (double)(t.QuadPart - g_xbox_vblank_qpc) * 1000 / f.QuadPart;
    { extern void cvs2_settings_frame(void); cvs2_settings_frame(); }
    {   /* the fight rules: never changed between a match's loading and its end */
        extern void cvs2_rules_frame(int in_match, int menu); uint32_t s = *(uint32_t *)(g_xbox_mem_offset + (uintptr_t)CVS2_STATE); const uint8_t *b = s ? (const uint8_t *)(g_xbox_mem_offset + (uintptr_t)s) : NULL;
        cvs2_rules_frame(b && b[0] == 2 && b[1] == 1 && b[2] == 2 && b[3] == 2, b && (b[0] == 1 || b[0] == 3));
    }
    { extern void cvs2_voice_test_frame(void); cvs2_voice_test_frame(); }
#if !defined(_WIN32) && !defined(CVS2_BOT_ONLY)
    { extern void port_touch_eo(int eo); extern int cvs2_eo_fight(void); port_touch_eo(cvs2_eo_fight()); }
#endif
    { extern int cvs2_net_judge(void); extern void cvs2_auto_frame(double); if (cvs2_net_judge() && !cvs2_frame_held) cvs2_auto_frame(ms); }
    if (cvs2_frame_held) { cvs2_frame_held = 0; seen = v; }
    n++; hist[ms < 32 ? (int)(ms / 4) : 8]++;
    if (v != seen) {
        late++; skip = mode;
        double me = 0, all = 0; unsigned pf = 0;
        if (log) usage(&me, &all, &pf, ms);
        if (log) fprintf(stderr, "[FRAME] %u: took %.1f ms (ran %.1f, others %.1f, %u faults), %u vblank%s passed, the last %.1f ms ago%s\n", n, ms, me, all - me, pf, v - seen, v - seen > 1 ? "s" : "", ago, skip ? "" : ", waits for the next");
    }
    if (log && v != seen) waits_log(1, f.QuadPart / 1000.0);
    if (!skip) { extern int cvs2_net_turbo(void); if (cvs2_net_turbo()) skip = 1; }
    if (!skip) orig();
    seen = xbox_VblankCount(); QueryPerformanceCounter(&back);
    if (skip) seen = v;
    if (log) { usage(NULL, NULL, NULL, 0); waits_log(0, 1); }
    if (log && n % 1800 == 0) {
        fprintf(stderr, "[FRAME] 1800 frames, %u late; made in <4 %u <8 %u <12 %u <16 %u <20 %u <24 %u <28 %u <32 %u more %u ms\n", late, hist[0], hist[1], hist[2], hist[3], hist[4], hist[5], hist[6], hist[7], hist[8]);
        late = 0; memset(hist, 0, sizeof hist);
    }
    return skip;
}
