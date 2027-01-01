/* recomp_manual.c - hand-written pieces the generated code calls (scripts/patch_gen.py puts the calls in), overrides
 * for indirect calls, and the generated code's diagnostics. Carried over from the MvC2 port: both games link the same
 * XDK (5028), so the library routines are the same and only their addresses differ. Those come from cvs2_region.h,
 * which patch_gen.py writes for each region. */
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <windows.h>
#include "cvs2_region.h"

typedef void (*recomp_func_t)(void);
extern volatile uint32_t g_icall_trace[16];
extern volatile uint32_t g_icall_trace_idx;
extern volatile uint64_t g_icall_count;
extern ptrdiff_t g_xbox_mem_offset;
#ifndef RECOMP_REGS_SLOT   /* Android: port/include/recomp_regs.h */
extern __declspec(thread) uint32_t g_eax, g_ecx, g_edx, g_esp;
#endif
extern void *g_nv2a_flush_event;   /* set as the pushbuffer thread clears the PFB flush bit */
#define KM32(a) (*(volatile uint32_t *)((uintptr_t)(uint32_t)(a) + g_xbox_mem_offset))

/* The idle thread counts in a bare loop until the game ends. All guest threads share one host core, so it sleeps. */
extern void CVS2_FN_IDLE(void);
static void idle_thread_nospin(void)
{
    while (KM32(CVS2_IDLE_FLAG) == 0) Sleep(20);
    CVS2_FN_IDLE();
}

/* ---- KickOff's flush wait without a tight spin (sub_002893C0, loc_00289400) ----
 *
 * The generated KickOff sets the PFB flush bit and re-reads it in a bare loop until the pushbuffer thread clears
 * it, which it does when it is done with the previous segment, or when a held flip's vblank has passed (up to a
 * frame). That loop never yields: on a 2-core/4-thread laptop it took the core the guest threads are pinned to
 * (so the title's other threads, audio among them, waited for its quantum to end) and slowed the pushbuffer thread
 * on the other half of the same physical core. Same wait here, called just before the loop (patch_gen.py
 * 'cvs2_kick_flush_wait'), so the generated test then finds the bit clear: a few pauses for the usual short
 * acknowledgement, then a yield per pass, so whatever else is ready on this core runs. */
unsigned long long g_kick_wait_ticks;   /* QPC ticks the title spent in this wait (RECOMP_GPU_STATS) */
unsigned g_kick_waits, g_kick_long_waits, g_kick_self_acks; unsigned long long g_kick_wait_max, g_kick_wake_ticks;   /* wake: from the bit's clearing to this thread running again */
extern volatile LONGLONG g_nv2a_flush_qpc;
static volatile uint32_t s_kick_blk, s_kick_put;     /* the last kick */
static void kick_flush_wait(uint32_t regs)
{
    volatile uint32_t *fl = &KM32(regs + 0x100410u);
    unsigned n = 0;
    LARGE_INTEGER a, b;
    static int spin = -1;
    static int yield = -1;
    if (spin < 0) spin = getenv("RECOMP_KICK_SPIN") != NULL;   /* the old bare loop, to compare */
    if (yield < 0) yield = getenv("CVS2_KICK_YIELD") != NULL;  /* the yielding loop before 1.1.0, to compare */
    if (spin || !(*fl & 0x10000u)) return;
    /* Not waited for at all on Linux and Android: on the console the flush never waits for the drawing either, and D3D has
     * its own fences for memory it uses again. Waking the pushbuffer thread and being woken by it is half a millisecond on
     * a phone, a dozen times a frame: a fight ran at 40 frames a second with the wait and at 57 without. The pictures drawn
     * are the same (CVS2_DRAW_HASH in port/src/render_gpu.c, against a run with RECOMP_FLIP_DRAIN=2).
     * It needs RECOMP_FENCE_EXEC: without it a fence passed before its commands were kicked, and one fight frame in a
     * hundred showed a sprite page the game had already written again.
     * CVS2_KICK_ACK=0: wait (Windows, as released); 1: only while something is left to draw; 2: never. With a flip held
     * for its vblank the wait is what holds the title, so it stays. */
    {
        static int ack = -1;
        if (ack < 0) { const char *e = getenv("CVS2_KICK_ACK"); ack = e ? atoi(e) :
#ifdef _WIN32
                0;
#else
                2;
#endif
            if (getenv("RECOMP_FLIP_PACING")) ack = 0; }
        if (ack == 2 || (ack == 1 && s_kick_blk && ((KM32(s_kick_blk + 0x44u) ^ s_kick_put) & 0x0FFFFFFCu) == 0)) {
            InterlockedAnd((volatile LONG *)fl, (LONG)~0x10000);
            g_kick_self_acks++;
            return;
        }
    }
    QueryPerformanceCounter(&a);
#ifndef _WIN32
    /* A thread that blocks on a phone is back 0.1 ms later at best, and a screen of text has a kick per letter: with a
     * core of its own to do it on (port/src/main_posix.c), the usual short acknowledgement is waited for awake. */
    static long us = -1;
    if (us < 0) { const char *e = getenv("CVS2_KICK_SPIN_US"); us = e ? atol(e) : getenv("RECOMP_GPU_CPUS") ? 60 : 0; }
    if (us) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        do { for (n = 0; n < 32u && (*fl & 0x10000u); n++) YieldProcessor(); QueryPerformanceCounter(&b); }
        while ((*fl & 0x10000u) && (b.QuadPart - a.QuadPart) * 1000000 < us * f.QuadPart);
        n = 0;
    }
#endif
    while (*fl & 0x10000u) {
        if (++n < 64u) YieldProcessor();
        else if (yield || !g_nv2a_flush_event) {
#ifdef _WIN32
            if (!SwitchToThread()) { YieldProcessor(); YieldProcessor(); }
#else
            sched_yield();
#endif
        }
        /* Blocked, not yielding: SwitchToThread gave this core to any ready thread, another program's at any
         * priority included, for a whole time slice. All the title's threads share this one core, so a busy
         * background program cost 1-2 frames each time (60 fps down to 43 with one at 50% on the core). The
         * pushbuffer thread sets the event as it clears the bit, and the wake takes the core straight back.
         * The 1 ms timeout is only a backstop: the bit is read again either way. */
        else WaitForSingleObject((HANDLE)g_nv2a_flush_event, 1);
    }
    QueryPerformanceCounter(&b);
    g_kick_wait_ticks += (unsigned long long)(b.QuadPart - a.QuadPart);
    g_kick_waits++;
    { LONGLONG c = g_nv2a_flush_qpc; if (c > a.QuadPart && c < b.QuadPart) g_kick_wake_ticks += (unsigned long long)(b.QuadPart - c); }
    if ((unsigned long long)(b.QuadPart - a.QuadPart) > g_kick_wait_max) g_kick_wait_max = (unsigned long long)(b.QuadPart - a.QuadPart);
    if (n >= 64u) g_kick_long_waits++;
}

void cvs2_kick_flush_wait(uint32_t regs)
{
    kick_flush_wait(regs);
#ifndef _WIN32
    /* KickOff's sfence: the commands are in memory before DMA_PUT says so. An ARM core may show the two the other way
     * round (a PC does not), and the pushbuffer thread then read what the ring held a lap ago. */
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

/* ---- D3D's wait for a fence (sub_002895C0, loc_002896C0, patch_gen.py) ----
 *
 * The generated code reads the fence word in a bare loop until the GPU has passed `want`. With RECOMP_FENCE_EXEC the word
 * moves only when the pushbuffer thread meets the title's own release. Same wait here, called just before the loop; it
 * yields after a moment, for the title's other threads share this core. If all that was kicked has been drawn and the
 * word still has not come, it never will (a room match froze so on a tablet): say so, and take it as passed. */
void cvs2_fence_wait(uint32_t dev, uint32_t want)
{
    extern int xbox_Nv2aFenceExecMode(void);
    uint32_t va = KM32(dev + 0x30u), cur = KM32(dev + 0x2Cu), age = cur - want;
    unsigned n = 0;
    DWORD t0 = 0, idle = 0, now;
    if (!xbox_Nv2aFenceExecMode() || age >= cur - KM32(va)) return;    /* Windows, as released: the generated loop */
    { extern void xbox_Nv2aKickHint(void); xbox_Nv2aKickHint(); }
    while (age < cur - KM32(va)) {
        if (++n < 200u) { YieldProcessor(); continue; }
        if (n < 400u) { SwitchToThread(); continue; }
        Sleep(1);
        now = GetTickCount();
        if (!t0) t0 = now;
        if (!s_kick_blk || ((KM32(s_kick_blk + 0x44u) ^ s_kick_put) & 0x0FFFFFFCu)) { idle = 0; continue; }
        if (!idle) { idle = now; continue; }
        if (now - idle < 100u) continue;
        {
            static volatile LONG lost;
            LONG k = InterlockedIncrement(&lost);
            if (k <= 20) fprintf(stderr, "[FENCE] fence %08X never came (the word is %08X, submitted %08X, GET = PUT = %08X, waited %u ms): taken as passed (%ld)\n",
                                 want, KM32(va), cur, s_kick_put, (unsigned)(now - t0), (long)k);
            if (k <= 2) {               /* where the title put it, and what was read of late */
                extern void nv2a_pb_seg_report(void);
                uint32_t t = KM32(dev + 0x48u), m = KM32(dev + 0x38u), i;
                for (i = 0; i <= m && i < 256u; i++) if (KM32(t + i * 12u) == want) {
                    uint32_t a = KM32(t + i * 12u + 4u);
                    fprintf(stderr, "[FENCE] its release is at %08X: %08X %08X\n", a, KM32(a), KM32(a + 4u));
                }
                nv2a_pb_seg_report();
            }
        }
        KM32(va) = want;
        break;
    }
#ifndef _WIN32
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
#endif
}

/* A voice's end noticed after the game let the sound go (sub_002B6FF1, patch_gen.py): nothing to do but say so. */
void cvs2_voice_gone(uint32_t voice)
{
    static volatile LONG n;
    LONG k = InterlockedIncrement(&n);
    if (k <= 5) fprintf(stderr, "[SOUND] voice %u ended after its sound was let go (%ld)\n", voice, (long)k);
}

/* ---- Flip drain: the frame is drawn before the title starts the next one ----
 *
 * MvC2 writes its sprite tiles with the CPU into a few shared 128x128 P8 pages and draws them
 * straight away, with no fence: on the console the GPU finishes a 2D frame within about a
 * millisecond of the Swap's kickoff, long before the next frame's tiles are written. Our
 * executor needs several ms per frame (hundreds of D3D11 calls) while the recompiled CPU runs
 * faster than the console's, so the title rewrote pages the executor had not drawn yet: Ryu's
 * Shinku Hadoken body segments came out as copies of the beam's head ("tiled chevrons").
 * Called right after KickOff writes DMA_PUT (patch_gen.py 'cvs2_kick_put'): when the segment
 * just submitted holds a FLIP_STALL (the end of a frame), wait until the executor has consumed
 * it, i.e. DMA_GET == PUT. The KickOffs inside a frame do not wait.
 * RESULT (10-27): did NOT change the beam (DEL capture on the drained build still shows the "D" segments),
 * so the race is not the cause. Kept OPT-IN (RECOMP_FLIP_DRAIN=1) as a diagnostic: ~3.5 ms wait per frame. */
static int seg_has_flip(uint32_t a, uint32_t b)
{
    uint32_t p = a, n = 0;
    while (p != b && n++ < 400000u) {
        uint32_t w = KM32(0x80000000u | p), q = p;
        if ((w & 0xE0000003u) == 0x20000000u) { p = w & 0x1FFFFFFCu; continue; }    /* old-style jump */
        if ((w & 3u) == 1u) { p = w & 0x0FFFFFFCu; continue; }                         /* jump */
        if ((w & 3u) == 2u || (w & 0xFFFF0003u) == 0x00020000u) { p += 4; continue; } /* call / return: not followed */
        if ((w & 0x00030003u) == 0u) {
            uint32_t count = (w >> 18) & 0x7FFu, subch = (w >> 13) & 7u, method = w & 0x1FFCu;
            int noninc = (w & 0xE0000000u) == 0x40000000u;
            if (subch == 0 && count && (noninc ? method == 0x0130u : (method <= 0x0130u && 0x0130u < method + 4u * count)))
                return 1;                                                              /* NV097_FLIP_STALL */
            p += 4u + 4u * count;
        } else
            p += 4;
        p &= 0x0FFFFFFCu;
        if (q < b && p > b) break;                                                     /* ran past PUT: lost sync */
    }
    return 0;
}

void cvs2_kick_put(uint32_t blk, uint32_t put)
{
    s_kick_blk = blk; s_kick_put = put;
    static int on = -1;
    static uint32_t prev;
    static unsigned waits, timeouts;
    static unsigned long long wait_us;
    uint32_t p0 = prev;
    LARGE_INTEGER f, t0, t1;
    if (on < 0) { const char *e = getenv("RECOMP_FLIP_DRAIN"); on = e ? atoi(e) : 0; }    /* 2: at every kick */
    prev = put;
    if (!on || !p0 || p0 == put || (on == 1 && !seg_has_flip(p0, put)))
        return;
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0);
    {
        extern void xbox_Nv2aKickHint(void);
        unsigned n = 0;
        xbox_Nv2aKickHint();
        while ((KM32(blk + 0x44u) & 0x0FFFFFFCu) != (put & 0x0FFFFFFCu)) {     /* DMA_GET */
            QueryPerformanceCounter(&t1);
            if ((t1.QuadPart - t0.QuadPart) * 1000 / f.QuadPart > 250) { timeouts++; break; }
            if (++n < 2000u) SwitchToThread(); else Sleep(0);
        }
    }
    QueryPerformanceCounter(&t1);
    waits++; wait_us += (unsigned long long)((t1.QuadPart - t0.QuadPart) * 1000000 / f.QuadPart);
    if (waits % 1800u == 0)
        fprintf(stderr, "[FLIPDRAIN] %u frames, avg wait %llu us, timeouts %u\n", waits, wait_us / waits, timeouts);
}

int recomp_kick_fast(void) { extern void xbox_Nv2aKickHint(void); xbox_Nv2aKickHint(); return 0; }

static CRITICAL_SECTION s_adx_cs;
static volatile LONG s_adx_init, s_adx_waits, s_adx_holder, s_adx_holds;   /* who has it and how often, for the log */
static __declspec(thread) int s_adx_depth;                   /* this thread's holds */
static __declspec(thread) int s_adx_missed;                  /* ... and takes given up on */
/* The last takes (+) and gives (-), with the game's return addresses on the stack: who has it, when it is not free. */
static struct { DWORD tid; int depth; uint32_t at[6]; } s_adx_ev[256];
static volatile LONG s_adx_evn;
static void adx_note(int depth)
{
    unsigned i = (unsigned)InterlockedIncrement(&s_adx_evn) & 255, k, n = 0;
    s_adx_ev[i].tid = GetCurrentThreadId();
    s_adx_ev[i].depth = depth;
    for (k = 0; k < 40 && n < 6; k++) {
        uint32_t v = KM32(g_esp + k * 4);
        if (v > 0x11000u && v < 0x2C0000u) s_adx_ev[i].at[n++] = v;
    }
    while (n < 6) s_adx_ev[i].at[n++] = 0;
}
static void adx_tell(DWORD tid)
{
    static volatile LONG times;
    unsigned k, i, n = 0;
    if (InterlockedIncrement(&times) > 2) return;
    for (k = 0; k < 256 && n < 40; k++) {
        i = ((unsigned)s_adx_evn - k) & 255;
        if (!s_adx_ev[i].tid || (k > 12 && s_adx_ev[i].tid != tid)) continue;
        n++;
        fprintf(stderr, "[MUSICLOCK]  %u ago: thread %lu %s, from %08X %08X %08X %08X %08X %08X\n", k, s_adx_ev[i].tid, s_adx_ev[i].depth > 0 ? "took it" : "gave it",
                s_adx_ev[i].at[0], s_adx_ev[i].at[1], s_adx_ev[i].at[2], s_adx_ev[i].at[3], s_adx_ev[i].at[4], s_adx_ev[i].at[5]);
    }
}
void cvs2_adx_lock(void)
{
    ULONGLONG t0 = 0;
    int n = 0;
    LONG w;
    while (s_adx_init != 2) {
        if (InterlockedCompareExchange(&s_adx_init, 1, 0) == 0) { InitializeCriticalSection(&s_adx_cs); InterlockedExchange(&s_adx_init, 2); }
        else Sleep(0);
    }
    while (s_adx_missed || !TryEnterCriticalSection(&s_adx_cs)) {
        if (s_adx_missed) { s_adx_missed++; return; }        /* inside one given up on: the same way out */
        if (!t0) t0 = GetTickCount64();
        if (n++ < 200) SwitchToThread(); else Sleep(1);
        if (GetTickCount64() - t0 < 5000) continue;
        fprintf(stderr, "[MUSICLOCK] not free after 5 s, going on without it (thread %lu; thread %ld has it, %ld times)\n",
                GetCurrentThreadId(), s_adx_holder, s_adx_holds);
        adx_tell((DWORD)s_adx_holder);
        fflush(stderr);
        s_adx_missed++;
        return;
    }
    s_adx_depth++;
    s_adx_holder = (LONG)GetCurrentThreadId(); s_adx_holds = s_adx_depth;
    adx_note(s_adx_depth);
    if (!t0) return;
    w = InterlockedIncrement(&s_adx_waits);                  /* two threads were at the music at once */
    t0 = GetTickCount64() - t0;
    if (t0 >= 100 || (w & (w - 1)) == 0) {
        fprintf(stderr, "[MUSICLOCK] kept two threads apart %ld times (this one waited %llu ms)\n", w, (unsigned long long)t0);
        fflush(stderr);
    }
}
void cvs2_adx_unlock(void)
{
    if (s_adx_missed) { s_adx_missed--; return; }
    if (s_adx_depth <= 0) return;                            /* not this thread's */
    adx_note(-s_adx_depth);
    s_adx_depth--;
    s_adx_holds = s_adx_depth;
    LeaveCriticalSection(&s_adx_cs);
}

recomp_func_t recomp_lookup_manual(uint32_t xbox_va)
{
    if (xbox_va == CVS2_VA_IDLE) return idle_thread_nospin;
    if (xbox_va == 0xFEACC000u) { extern recomp_func_t cvs2_account_thread(void); return cvs2_account_thread(); }     /* cvs2_account.c */
    return (recomp_func_t)0;
}

const char *cvs2_ring_error_line(void) { return NULL; }

void recomp_icall_fail_log(uint32_t va)
{
    fprintf(stderr, "[ICALL] Failed to resolve VA 0x%08X (total calls: %llu)\n",
            va, (unsigned long long)g_icall_count);

    /* Dump last 16 call targets from the ring buffer */
    fprintf(stderr, "  Recent ICALL targets:\n");
    for (int i = 0; i < 16; i++) {
        int idx = (g_icall_trace_idx - 16 + i) & 15;
        if (g_icall_trace[idx])
            fprintf(stderr, "    [%2d] 0x%08X\n", i, g_icall_trace[idx]);
    }
    fflush(stderr);
}

/* An indirect call whose target is not code: a null or wild function pointer.
 *
 * Skipping these is right -- calling a data address is worse -- but skipping
 * them *silently* is not. They almost always arrive inside a loop, so the
 * symptom is a hang with no output rather than a diagnosable null vtable call.
 *
 * Rate-limited per address: a spin can produce millions of these, and the
 * useful information is which addresses occur, not how often.
 */
void recomp_icall_not_code_log(uint32_t va)
{
    enum { SLOTS = 16 };
    static uint32_t seen[SLOTS];
    static uint64_t hits[SLOTS];
    static int count;
    int i;

    for (i = 0; i < count; i++)
        if (seen[i] == va)
            break;
    if (i == count) {
        if (count == SLOTS)
            return;
        seen[count] = va;
        hits[count] = 0;
        count++;
    }
    hits[i]++;
    /* Report at 1, 10, 100, 1000 ... rather than once. A single line says a
     * wild pointer was skipped; the progression says it is being skipped in a
     * loop, which is the difference between a curiosity and the reason the
     * title is hung. */
    {
        uint64_t n = hits[i];
        while (n >= 10 && n % 10 == 0)
            n /= 10;
        if (n != 1)
            return;
    }
    fprintf(stderr, "[ICALL] target 0x%08X is not code -- skipped %llu time(s) "
                    "(null or wild function pointer, at call #%llu)\n",
            va, (unsigned long long)hits[i],
            (unsigned long long)g_icall_count);
    fflush(stderr);
}

/*  Untranslated instructions 
 *
 * The lifter emits RECOMP_UNIMPL(text, va) at every instruction it has no
 * translation for, in place of the bare comment it used to leave. The
 * instruction is still a no-op; this only stops the omission being silent.
 * RECOMP_UNIMPL_TRAP=1 aborts at the first hit, at the guest address of the
 * cause rather than wherever the damage surfaces. */
#include <stdlib.h>

void recomp_unimpl(const char *text, uint32_t va)
{
    static int printed;
    static int stop = -1;               /* the title's timers come here hundreds of times a second */
    if (stop < 0) { const char *trap = getenv("RECOMP_UNIMPL_TRAP"); stop = trap && *trap && *trap != '0'; }

    if (printed < 50 || stop) {
        printed++;
        fprintf(stderr,
                "[UNIMPL] untranslated instruction REACHED: `%s` at 0x%08X"
                " (a no-op; set RECOMP_UNIMPL_TRAP=1 to stop here)\n",
                text, va);
        fflush(stderr);
    }
    if (stop) abort();
}

extern ptrdiff_t g_xbox_mem_offset;
/* RECOMP_NO_CANCEL_GUARD=1 turns the P0 check off (A/B tests only). */
int cvs2_p0_off(void) { static int v = -1; if (v < 0) v = getenv("RECOMP_NO_CANCEL_GUARD") != NULL; return v; }
void cvs2_cancel_completed(uint32_t req)
{
    static volatile LONG n;
    LONG k = InterlockedIncrement(&n);
    if (k <= 20) {
        fprintf(stderr, "  [CANCELDONE] req=%08X already completed when XpCancelRequest ran; not queued on the cancel list (#%ld)\n", req, (long)k);
        fflush(stderr);
    }
}

void cvs2_cancel_seen(uint32_t req, uint32_t flags)
{
    static volatile LONG n;
    LONG k = InterlockedIncrement(&n);
    if (k <= 30) {
        fprintf(stderr, "  [XPCANCEL] #%ld req=%08X flags22=%02X\n", (long)k, req, flags);
        fflush(stderr);
    }
}

