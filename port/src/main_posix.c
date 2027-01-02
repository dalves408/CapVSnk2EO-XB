/* main_posix.c - the start-up for Linux and Android: src/main.c's WinMain, in the same order.
 * The game files are in game_files (or game) in the program's folder or the current one; what the game keeps goes to
 * data beside it (cvs2_paths.c). */
#include <windows.h>
#include <signal.h>
#include <sched.h>
#include <ucontext.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/resource.h>
#include <dlfcn.h>
#include <locale.h>
#include <dirent.h>
#include <sys/syscall.h>
#include <xbox/xboxrecomp.h>
#include "port.h"
extern int recomp_dispatch_init(void);
#include "cvs2_room.h"
extern int cvs2_room_role(void);
#include "cvs2_region.h"
#include "cvs2_diag.h"
#include "render_gpu.h"

#ifndef RECOMP_REGS_SLOT   /* Android: port/include/recomp_regs.h */
extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi;
#endif
extern ptrdiff_t g_xbox_mem_offset;
extern volatile uint32_t g_icall_trace[16], g_icall_trace_idx;
typedef struct MCPXAPUState MCPXAPUState;
extern MCPXAPUState *mcpx_apu_init_standalone(uint8_t *ram_ptr);
extern MCPXAPUState *g_apu_state;
extern int  xbox_PosixMmioFault(void *ucv, uintptr_t fault);
extern void xbe_entry_point(void);

static void *flusher(void *u) { (void)u; for (;;) { usleep(200000); fflush(stderr); } return NULL; }

/* Hardware registers are answered by their faults; any other fault is a crash, reported and then left to the system. */
static __thread int t_in_report;
static void on_fault(int sig, siginfo_t *si, void *ucv)
{
    int e = errno;
    if (!t_in_report && (sig == SIGSEGV || sig == SIGBUS) && xbox_PosixMmioFault(ucv, (uintptr_t)si->si_addr)) { errno = e; return; }
    if (!t_in_report) {
        ucontext_t *uc = (ucontext_t *)ucv;
        uintptr_t pc;
        Dl_info di;
        int i, n = 0;
        t_in_report = 1;
#if defined(__aarch64__)
        pc = (uintptr_t)uc->uc_mcontext.pc;
#else
        pc = (uintptr_t)uc->uc_mcontext.gregs[REG_RIP];
#endif
        memset(&di, 0, sizeof di);
        dladdr((void *)pc, &di);
        fprintf(stderr, "[CRASH] signal %d at %p (%s+0x%lx, file offset 0x%lx), address %p, guest 0x%08X\n", sig, (void *)pc,
                di.dli_sname ? di.dli_sname : "?", di.dli_saddr ? (unsigned long)(pc - (uintptr_t)di.dli_saddr) : 0ul,
                di.dli_fbase ? (unsigned long)(pc - (uintptr_t)di.dli_fbase) : 0ul, si->si_addr,
                (uint32_t)((uintptr_t)si->si_addr - (uintptr_t)g_xbox_mem_offset));
        fprintf(stderr, "  eax=%08X ecx=%08X edx=%08X ebx=%08X esi=%08X edi=%08X esp=%08X\n", g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_esp);
        {
#if defined(__aarch64__)
            uintptr_t fp = (uintptr_t)uc->uc_mcontext.regs[29], sp = (uintptr_t)uc->uc_mcontext.sp;
#else
            uintptr_t fp = (uintptr_t)uc->uc_mcontext.gregs[REG_RBP], sp = (uintptr_t)uc->uc_mcontext.gregs[REG_RSP];
#endif
            fprintf(stderr, "  called from:");
            for (i = 0; i < 24 && fp > sp && fp < sp + (1u << 20) && !(fp & 7); i++) {
                uintptr_t *f = (uintptr_t *)fp;
                fprintf(stderr, " 0x%lx", (unsigned long)(f[1] - (uintptr_t)di.dli_fbase));
                if (f[0] <= fp) break;
                fp = f[0];
            }
            fprintf(stderr, "\n");
        }
        fprintf(stderr, "  recent indirect calls:");
        for (i = 0; i < 16; i++) fprintf(stderr, " %08X", g_icall_trace[(g_icall_trace_idx + i) & 15]);
        fprintf(stderr, "\n");
        fflush(stderr);
        if (g_xbox_mem_offset && g_esp) {
            const uint32_t *sp = (const uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp);
            for (i = 0; i < 256 && n < 24; i++)
                if (sp[i] > g_xbox_code_lo && sp[i] < g_xbox_code_hi) { fprintf(stderr, "    [esp+%d] %08X\n", i * 4, sp[i]); n++; }
        }
        cvs2_diag_flush();
    }
    signal(sig, SIG_DFL);      /* the instruction runs again, and the system takes it (core dump, tombstone) */
}

void port_crash_reports(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER | SA_ONSTACK;
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); sigaction(SIGILL, &sa, NULL); sigaction(SIGFPE, &sa, NULL); sigaction(SIGABRT, &sa, NULL);
}

/* CVS2_STACKS=<seconds> (tests): that long after the start, and again each time as long, where every thread is: its host
 * program counter and frames, and what looks like return addresses on its guest stack. */
extern char __executable_start[] __attribute__((weak));
static void on_where(int sig, siginfo_t *si, void *ucv)
{
    ucontext_t *uc = (ucontext_t *)ucv;
    uintptr_t pc, fp, sp, base = (uintptr_t)__executable_start;
    char name[32] = "", line[1400];
    int i, n, k = 0, e = errno;
    (void)sig; (void)si;
#if defined(__aarch64__)
    pc = (uintptr_t)uc->uc_mcontext.pc; fp = (uintptr_t)uc->uc_mcontext.regs[29]; sp = (uintptr_t)uc->uc_mcontext.sp;
    k = snprintf(line, sizeof line, "lr=%lx ", (unsigned long)(uc->uc_mcontext.regs[30] - base));
#else
    pc = (uintptr_t)uc->uc_mcontext.gregs[REG_RIP]; fp = (uintptr_t)uc->uc_mcontext.gregs[REG_RBP]; sp = (uintptr_t)uc->uc_mcontext.gregs[REG_RSP];
    line[0] = 0;
#endif
    pthread_getname_np(pthread_self(), name, sizeof name);
    for (i = 0; i < 12 && fp > sp && fp < sp + (1u << 20) && !(fp & 7); i++) {
        uintptr_t *f = (uintptr_t *)fp;
        k += snprintf(line + k, sizeof line - (size_t)k, " %lx", (unsigned long)(f[1] - base));
        if (f[0] <= fp) break;
        fp = f[0];
    }
    k += snprintf(line + k, sizeof line - (size_t)k, " | guest");
    if (g_xbox_mem_offset && g_esp > 0x10000 && g_esp < 0x4000000) {
        const uint32_t *g = (const uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp);
        for (i = n = 0; i < 160 && n < 10 && g_esp + (uint32_t)i * 4 < 0x4000000; i++)
            if (g[i] > g_xbox_code_lo && g[i] < g_xbox_code_hi) { k += snprintf(line + k, sizeof line - (size_t)k, " %08X", g[i]); n++; }
    }
    fprintf(stderr, "[WHERE] %d %s pc=%lx %s\n", (int)gettid(), name, (unsigned long)(pc - base), line);
    errno = e;
}
void port_dump_threads(void)
{
    struct sigaction sa;
    struct dirent *t;
    DIR *d = opendir("/proc/self/task");
    if (!d) return;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_where; sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigaction(SIGUSR2, &sa, NULL);
    while ((t = readdir(d)) != NULL) if (t->d_name[0] != '.' && atoi(t->d_name) != (int)gettid()) { syscall(SYS_tgkill, getpid(), atoi(t->d_name), SIGUSR2); usleep(3000); }
    closedir(d);
}
static void *where_thread(void *u)
{
    unsigned secs = (unsigned)(uintptr_t)u;
    for (;;) {
        sleep(secs);
        fprintf(stderr, "[WHERE] ---- base %p\n", (void *)__executable_start);
        {   /* CVS2_PEEK=<address>[:<words>],...: those words of the game's memory */
            const char *e = getenv("CVS2_PEEK");
            while (e && *e) {
                char *q;
                unsigned long at = strtoul(e, &q, 16), n = 1, i;
                if (q == e) break;
                if (*q == ':') n = strtoul(q + 1, &q, 10);
                if (at < 0x10000 || at + n * 4 > 0x4000000) break;
                fprintf(stderr, "[PEEK] %08lX", at);
                for (i = 0; i < n && i < 64; i++) fprintf(stderr, " %08X", *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + at + i * 4));
                fprintf(stderr, "\n");
                e = *q ? q + 1 : q;
            }
        }
        port_dump_threads();
    }
}

#ifdef CVS2_HAS_UPDATE
#include "cvs2_update.h"
#endif
static int load_xbe(const char *dir, void **data, size_t *size)
{
    char p[1100];
    FILE *f;
    long n;
    snprintf(p, sizeof p, "%s/default.xbe", dir);
    if (!(f = fopen(p, "rb"))) return 0;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    *data = n > 0 ? malloc((size_t)n) : NULL;
    *size = (size_t)n;
    if (!*data || fread(*data, 1, (size_t)n, f) != (size_t)n) { fclose(f); return 0; }
    fclose(f);
#ifdef CVS2_HAS_UPDATE
    if (!cvs2_update(data, size)) { fprintf(stderr, "[BOOT] %s is not the USA disc's\n", p); free(*data); *data = NULL; *size = 0; return 0; }
#endif
    return 1;
}

/* The game's own threads share one core, as on the console: the fastest there is (a phone's first core is a slow one),
 * and of equal ones the last, as the first takes most interrupts. */
static long cpu_number(int cpu, const char *file)
{
    char p[96];
    long v = 0;
    FILE *f;
    snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/%s", cpu, file);
    if ((f = fopen(p, "r")) != NULL) { if (fscanf(f, "%ld", &v) != 1) v = 0; fclose(f); }
    return v;
}

extern DWORD_PTR xbox_HostThreadMask;
/* A helper started by the graphics commands' thread would stay on that one's core. */
void port_rest_cores(void)
{
    cpu_set_t s;
    int i;
    if (!xbox_HostThreadMask) return;
#ifdef __ANDROID__
    SetThreadAffinityMask(GetCurrentThread(), xbox_HostThreadMask);         /* which remembers it, for port_pins_wait */
#else
    CPU_ZERO(&s);
    for (i = 0; i < (int)(8 * sizeof xbox_HostThreadMask); i++) if (xbox_HostThreadMask >> i & 1) CPU_SET(i, &s);
    sched_setaffinity(0, sizeof s, &s);
#endif
}

#ifdef __ANDROID__
/* Android forgets which core a thread asked for whenever the app goes to the back or comes to the front (win32_compat.c).
 * The game's threads then run side by side, which they never do on the console: its menus stood still for ever, often on
 * the white between two screens, and the sound broke up. Looked after ten times a second, every millisecond for the
 * seconds in which Android does it (port_pins_soon; a tenth of a second with the threads loose was enough to hang one start
 * in eight), and before an offline game goes on in the front. */
extern int xbox_ThreadPinsRenew(int *again);
static void pins_renew(int *off)
{
    static _Atomic unsigned times;
    int n;
    *off = xbox_ThreadPinsRenew(&n);
    if (n && ++times <= 40) fprintf(stderr, "[CORES] Android had taken %d threads off their cores: back again\n", n);
}
static sem_t s_pins_go;
static _Atomic int s_pins_quick;
void port_pins_soon(void) { s_pins_quick = 3000; sem_post(&s_pins_go); }        /* the app is leaving, or coming back */
static void *pins_watch(void *u)
{
    extern int port_window_background(void);
    int off;
    (void)u;
    setpriority(PRIO_PROCESS, (id_t)gettid(), -16);
    for (;;) {
        struct timespec t;
        if (s_pins_quick > 0) { s_pins_quick--; usleep(1000); }
        else {
            clock_gettime(CLOCK_REALTIME, &t);
            t.tv_nsec += port_window_background() ? 10000000 : 100000000;
            if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; }
            sem_timedwait(&s_pins_go, &t);
        }
        pins_renew(&off);
    }
    return NULL;
}
void port_pins_wait(void)
{
    int i, off = 1;
    for (i = 0; i < 100; i++) { pins_renew(&off); if (!off) return; usleep(10000); }
    fprintf(stderr, "[CORES] %d threads are not on their cores after a second\n", off);
}
#endif

static void pick_core(void)
{
    cpu_set_t set;
    long cap[64] = {0}, best = -1;
    unsigned long long fast = 0, slow = 0;
    int i, core = -1, have = 1;
    char p[32];
    if (sched_getaffinity(0, sizeof set, &set)) return;
    /* What the kernel says a core can do (1024: the fastest); a phone's little cores have nearly the clock of its big ones. */
    for (i = 0; i < 64; i++) if (CPU_ISSET(i, &set) && !(cap[i] = cpu_number(i, "cpu_capacity"))) have = 0;
    if (!have) for (i = 0; i < 64; i++) cap[i] = CPU_ISSET(i, &set) ? cpu_number(i, "cpufreq/cpuinfo_max_freq") : 0;
    for (i = 0; i < 64; i++) if (CPU_ISSET(i, &set) && cap[i] >= best) { best = cap[i]; core = i; }
    if (core < 0) return;
    if (!getenv("RECOMP_GUEST_CPUS")) { snprintf(p, sizeof p, "%d", core); setenv("RECOMP_GUEST_CPUS", p, 1); }
    /* The graphics commands: the other fast cores, where there are slow ones to keep them off. */
    for (i = 0; i < 64; i++) if (CPU_ISSET(i, &set) && i != core) { if (cap[i] * 10 >= best * 6) fast |= 1ull << i; else slow |= 1ull << i; }
    if (fast && slow && !getenv("RECOMP_GPU_CPUS")) { snprintf(p, sizeof p, "%llx", fast); setenv("RECOMP_GPU_CPUS", p, 1); }
#ifdef __ANDROID__
    /* All alike: nothing tells the system to keep the busy threads apart. On an RK3566 it left the graphics commands on the
     * game's core half of the time, and elsewhere they lost a third of theirs to small threads (a room's fight: 50 to 58
     * fps). So, of four cores or more, the game has one, the graphics commands one, and everything started from this thread
     * the others; the game's own are put on theirs one by one (xbox_GuestThreadPin), the graphics commands' by RECOMP_GPU_CPUS.
     * A room's game has that from the room's window already, and still has to move itself. */
    if (fast && !slow && (fast & (fast - 1))) {
        DWORD_PTR a, b;
        cpu_set_t rest = set;
        unsigned long long gpu = fast;
        const char *was = getenv("RECOMP_GPU_CPUS");
        int n = 0, top = 0;
        for (i = 0; i < 64; i++) if (fast >> i & 1) { n++; top = i; }
        if (n >= 3) gpu = 1ull << top;
        snprintf(p, sizeof p, "%llx", gpu);
        if (!was || !strcmp(was, p)) {
            GetProcessAffinityMask(GetCurrentProcess(), &a, &b);    /* remembers all of them, for xbox_GuestCpuMask */
            CPU_CLR(core, &rest);
            if (n >= 3) CPU_CLR(top, &rest);
            sched_setaffinity(0, sizeof rest, &rest);
            setenv("RECOMP_GPU_CPUS", p, 1);
            for (i = 0; i < (int)(8 * sizeof a); i++) if (CPU_ISSET(i, &rest)) xbox_HostThreadMask |= (DWORD_PTR)1 << i;
        }
    }
#endif
}

static char s_game[1024];
static void *s_xbe;
static size_t s_xbe_size;
static int guest_main(void);

#ifdef CVS2_RELEASE
/* The player build, as main.c's player_setup: nothing of a developer's environment, the log file, the saved window. */
static char s_ini[1100];
static void save_fullscreen(int on) { WritePrivateProfileStringA("display", "fullscreen", on ? "1" : "0", s_ini); }
static void player_setup(void)
{
    extern const char *cvs2_data_dir(void);
    extern void (*xbox_fb_fullscreen_changed)(int);
    extern char **environ;
    char p[1100], **e;
again:
    for (e = environ; *e; e++) if (!strncmp(*e, "RECOMP_", 7) && strchr(*e, '=')) { snprintf(p, sizeof p, "%.*s", (int)(strchr(*e, '=') - *e), *e); unsetenv(p); goto again; }
    cvs2_diag_log_start(cvs2_data_dir());
    snprintf(s_ini, sizeof s_ini, "%s\\settings.ini", cvs2_data_dir());
    snprintf(p, sizeof p, "%s\\SaveData", cvs2_data_dir());
    CreateDirectoryA(p, NULL);
    _putenv_s("RECOMP_SAVE_DIR", p);
    setenv("RECOMP_NO_KERNEL_LOG", "1", 1);
    setenv("CVS2_FULLSCREEN", GetPrivateProfileIntA("display", "fullscreen", 1, s_ini) || getenv("SteamDeck")
        || (getenv("RECOMPLAUNCHER_MODE") && !strcasecmp(getenv("RECOMPLAUNCHER_MODE"), "bigpicture")) ? "1" : "0", 1);
    xbox_fb_fullscreen_changed = save_fullscreen;
}
#endif

/* An Android device without a fast path for sound takes a big piece at a time (the Fire HD 8: 1536 samples, 32 ms). SDL
 * keeps two of our buffers ready; at the usual 2 x 512 a third of every piece was silence. Two of these hold a piece. */
static void sound_size(void)
{
#ifdef __ANDROID__
    const char *e = getenv("CVS2_AUDIO_FRAMES");
    int n = e ? atoi(e) : 0;
    char t[16];
    if (n <= 1024 || getenv("RECOMP_AUDIO_BUF_SAMPLES")) return;
    n = ((n + 1) / 2 + 63) & ~63;
    snprintf(t, sizeof t, "%d", n > 2048 ? 2048 : n);
    setenv("RECOMP_AUDIO_BUF_SAMPLES", t, 1);
#endif
}

int cvs2_port_main(int argc, char **argv)
{
    static const char *const defs[][2] = {   /* as in main.c, where each is explained */
        {"RECOMP_AC97_READY", "1"}, {"RECOMP_PB_EXEC", "1"}, {"RECOMP_FB_WINDOW", "1"}, {"RECOMP_VBLANK", "paced"},
        {"RECOMP_TITLE_KEVENTS", "1"}, {"RECOMP_KEYBOARD", "1"}, {"RECOMP_USB", "1"}, {"RECOMP_GUEST_CPUS", "one"},
        {"RECOMP_FENCE_EXEC", "1"},        /* memory is the game's again only once drawn: its kicks are not waited for here (recomp_manual.c, CVS2_KICK_ACK) */
        {"RECOMP_DISPATCH_GATE", "1"},
        {"RECOMP_GUEST_PRIO", "1"}, {"RECOMP_HC_PRIO", "0"},       /* the game's raises are its sound library's lock (win32_compat.c, s_high); the controller thread is not one of them */
    };
    static char errbuf[1 << 16];
    size_t i;
    pthread_t th;
#define game s_game
#define xbe s_xbe
#define xbe_size s_xbe_size

    __argc = argc; __argv = argv;
#ifndef __ANDROID__
    if (argc > 1 && !strcmp(argv[1], "--prepare")) { extern int port_prepare(int, char **); return port_prepare(argc, argv); }     /* RecompLauncher's setup step: no window */
#endif
#ifdef __ANDROID__
    { extern void port_android_driver(void); port_android_driver(); }          /* before anything asks for Vulkan */
#endif
    port_child_args(argc, argv);                 /* a game started by a room's window */
    setlocale(LC_ALL, "C");
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!getenv("RECOMP_STDERR_UNBUFFERED")) {
        setvbuf(stderr, errbuf, _IOFBF, sizeof errbuf);
        if (!pthread_create(&th, NULL, flusher, NULL)) pthread_detach(th);
    }
#ifdef CVS2_RELEASE
    player_setup();
#elif defined(__ANDROID__)
    /* Its files stay where 1.0 put them; "Report a problem" (Report.java) looks for the log in data/logs. */
    { extern const char *cvs2_data_dir(void); cvs2_diag_log_start(cvs2_data_dir()); }
#endif
    cvs2_diag_build_line();
    { extern void port_ship_files(void); port_ship_files(); }
    pick_core();
#ifdef __ANDROID__
    { pthread_t w; sem_init(&s_pins_go, 0, 0); s_pins_quick = 3000; if (!pthread_create(&w, NULL, pins_watch, NULL)) pthread_detach(w); }
#endif
    sound_size();
    for (i = 0; i < sizeof defs / sizeof defs[0]; i++) if (!getenv(defs[i][0])) setenv(defs[i][0], defs[i][1], 1);
    if (!getenv("RECOMP_NO_HEAP_RECLAIM")) setenv("RECOMP_HEAP_RECLAIM", "1", 1);

    {   /* the game files */
        extern const char *port_storage_big(void);
        char base[1024], *s;
        static const char *const names[] = { "game_files", "game" };
        const char *e = getenv("CVS2_GAME_DIR");
        GetModuleFileNameA(NULL, base, sizeof base);
        if ((s = strrchr(base, '\\')) != NULL) *s = 0;
        if (e && *e) { snprintf(game, sizeof game, "%s", e); load_xbe(game, &xbe, &xbe_size); }
        if (!xbe && port_storage_big()[0]) { snprintf(game, sizeof game, "%s/game_files", port_storage_big()); load_xbe(game, &xbe, &xbe_size); }     /* on the SD card */
        for (i = 0; i < 4 && !xbe && !port_storage_big()[0]; i++) {
            if (i < 2) snprintf(game, sizeof game, "%s/%s", base, names[i]); else snprintf(game, sizeof game, "%s", names[i - 2]);
            load_xbe(game, &xbe, &xbe_size);
        }
        if (!xbe && !port_storage_big()[0]) snprintf(game, sizeof game, "%s/game_files", base);          /* guest_main asks for the disc */
        if (!xbe && getenv("RECOMP_HEADLESS")) { port_fatal("The game files are missing: put your copy of the disc's files in a folder named game_files beside the game."); return 1; }
    }

    {
        const char *h = getenv("RECOMP_HEADLESS");
        if (h && *h && *h != '0') { extern void port_ui_headless(void); port_ui_headless(); port_renderer_install(); return guest_main(); }
    }
    return port_window_main(guest_main);
}

static int port_is_child(void) { int i; for (i = 1; i < __argc; i++) if (!strcmp(__argv[i], "--lobby-child")) return 1; return 0; }

static int guest_main(void)
{
    if (!xbe) {     /* the first start: the files are copied from the player's own disc */
        extern int port_first_run(char *dest, size_t n);
        if (!port_first_run(game, sizeof game) || !load_xbe(game, &xbe, &xbe_size)) return 1;
    }
    if (!port_is_child()) { extern int port_storage_page(char *game, size_t n); if (!port_storage_page(game, sizeof game)) return 1; }     /* to the SD card or back, asked for in the menu */
    { extern void cvs2_settings_init(void); cvs2_settings_init(); }          /* the same order as main.c */
    { extern void cvs2_room_init(void); cvs2_room_init(); }
    { extern int cvs2_room_lobby_main(void); if (cvs2_room_role() == 1) return cvs2_room_lobby_main(); }   /* the room's window: the game is a process of its own */
    { extern void cvs2_bot_init(void); cvs2_bot_init(); }
    { extern void cvs2_unlock_init(void); cvs2_unlock_init(); }
    { extern void cvs2_rules_init(void); cvs2_rules_init(); }
    { extern void cvs2_net_init(void); cvs2_net_init(); }
    { extern void cvs2_replay_init(void); cvs2_replay_init(); }
    { extern void cvs2_live_init(void); cvs2_live_init(); }
    { extern void cvs2_overlay_init(void); cvs2_overlay_init(); }
    { extern void cvs2_panel_init(void); cvs2_panel_init(); }
    { extern void cvs2_border_init(void); cvs2_border_init(); }
    { extern void xbox_set_vblank_hz(unsigned hz); const char *hz = getenv("RECOMP_VBLANK_HZ"); if (hz) xbox_set_vblank_hz((unsigned)atoi(hz)); }

    if (!xbox_MemoryLayoutInit(xbe, xbe_size)) { port_fatal("The game's memory could not be set up."); return 1; }
    g_xbox_mem_offset = xbox_GetMemoryOffset();
    port_crash_reports();
    if (getenv("CVS2_STACKS") && atoi(getenv("CVS2_STACKS")) > 0) {
        pthread_t w;
        if (!pthread_create(&w, NULL, where_thread, (void *)(uintptr_t)atoi(getenv("CVS2_STACKS")))) pthread_detach(w);
    }
    g_apu_state = mcpx_apu_init_standalone((uint8_t *)xbox_GetMemoryBase());
    { extern void xbox_OhciInit(void), xbox_NvnetInit(void); xbox_OhciInit(); xbox_NvnetInit(); }
    xbox_kernel_init();
    {
        extern void xbox_path_init(const char *, const char *);
#ifdef CVS2_RELEASE
        extern const char *cvs2_data_dir(void);
        char d[1024], p[1100];
        port_path(cvs2_data_dir(), d, sizeof d);
        snprintf(p, sizeof p, "%s/Partitions", d);
        xbox_path_init(game, p);
#else
        xbox_path_init(game, NULL);
#endif
    }
#ifdef __ANDROID__
    cvs2_diag_start(5, 0);                  /* a phone's player closes a game that stands still soon */
#else
    cvs2_diag_start(10, 0);
#endif
    { extern void xbox_FilePreload(const char *); xbox_FilePreload(game); }
    xbox_kernel_bridge_init();
    g_esp = XBOX_STACK_TOP;
    if (!recomp_dispatch_init()) fprintf(stderr, "[BOOT] flat dispatch unavailable; indirect calls will use the binary search\n");
    xbox_WatchdogStart();
    fprintf(stderr, "[BOOT] game %s, guest memory at %p\n", game, (void *)g_xbox_mem_offset);
    { extern int xbox_Nv2aMirrorFence(uint32_t, uint32_t, uint32_t); xbox_Nv2aMirrorFence(CVS2_D3D_DEVICE, 0x2Cu, 0x30u); }
    xbe_entry_point();
    xbox_kernel_shutdown();
    return 0;
}

#ifndef __ANDROID__
int main(int argc, char **argv) { return cvs2_port_main(argc, argv); }
/* What stops the game goes in the log and in a window of its own, which needs no graphics driver: started from a desktop there is
 * nobody to read a terminal. Closed by a key, a click or its cross. */
void port_fatal(const char *text)
{
    enum { W = 760, COL = 44 };
    SDL_Window *w; SDL_Renderer *r = NULL; SDL_Event e; int run = 1;
    fprintf(stderr, "%s\n", text); fflush(stderr);
    if (getenv("RECOMP_HEADLESS") || (!SDL_WasInit(SDL_INIT_VIDEO) && !SDL_Init(SDL_INIT_VIDEO)) || !SDL_IsMainThread()) return;
    if (!(w = SDL_CreateWindow("Capcom vs. SNK 2 EO", W, 220, 0)) || !(r = SDL_CreateRenderer(w, "software"))) { fprintf(stderr, "[WIN] no message: %s\n", SDL_GetError()); return; }
    while (run) {
        const char *t = text; int y = 58;
        SDL_SetRenderDrawColor(r, 30, 24, 22, 255); SDL_RenderClear(r);
        { SDL_FRect a = { 0, 0, W / 2, 8 }, b = { W / 2, 0, W / 2, 8 }; SDL_SetRenderDrawColor(r, 214, 44, 26, 255); SDL_RenderFillRect(r, &a); SDL_SetRenderDrawColor(r, 34, 98, 216, 255); SDL_RenderFillRect(r, &b); }
        SDL_SetRenderScale(r, 2, 2); SDL_SetRenderDrawColor(r, 255, 208, 72, 255); SDL_RenderDebugText(r, 14, 14, "The game cannot start");
        SDL_SetRenderDrawColor(r, 232, 222, 208, 255);
        while (*t) {                                         /* lines of whole words */
            char l[COL + 1]; size_t n = strlen(t), k;
            if (n > COL) { for (n = COL; n > 1 && t[n] != ' '; n--) {} if (n <= 1) n = COL; }
            for (k = 0; k < n; k++) if (t[k] == '\n') { n = k; break; }
            memcpy(l, t, n); l[n] = 0; SDL_RenderDebugText(r, 14, (float)y / 2, l); y += 24;
            t += n; while (*t == ' ' || *t == '\n') t++;
        }
        SDL_SetRenderDrawColor(r, 140, 128, 116, 255); SDL_RenderDebugText(r, 14, 92, "Press a key to close.");
        SDL_SetRenderScale(r, 1, 1); SDL_RenderPresent(r);
        if (SDL_WaitEventTimeout(&e, 500)) do run = run && e.type != SDL_EVENT_QUIT && e.type != SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.type != SDL_EVENT_KEY_DOWN && e.type != SDL_EVENT_MOUSE_BUTTON_DOWN; while (SDL_PollEvent(&e));
    }
    SDL_DestroyRenderer(r); SDL_DestroyWindow(w);
}
#endif
