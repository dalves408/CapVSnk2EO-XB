/* Unlock all: F9. Shin Akuma, God Rugal, Groove Edit with unlimited points, Extra Option and the boss battle, without earning them.
 *
 * Off by default. F9 turns it on and off and the choice is kept (unlock_all in the data folder); CVS2_UNLOCK_ALL=1 or 0
 * decides for one run. The menus read the unlocks when they open, so go back to the main menu after pressing it.
 *
 * The game keeps its unlocks among the settings it saves. The switch only changes them in memory: what was really earned
 * is kept here, and is put back while the game saves, loads, or decides whether something was just earned (patch_gen.py
 * wraps those five routines). So the save never holds an unlock that was not earned, one earned meanwhile is recorded,
 * and turning the switch off gives back exactly what was there. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include "cvs2_region.h"
#include "cvs2_settings.h"
extern ptrdiff_t g_xbox_mem_offset;
extern int (*xbox_fb_key_hook)(unsigned vk, long lparam, int down);
void cvs2_note_refresh(void);
#define B8(a)  (*(volatile uint8_t  *)((uintptr_t)(uint32_t)(a) + g_xbox_mem_offset))
#define B32(a) (*(volatile uint32_t *)((uintptr_t)(uint32_t)(a) + g_xbox_mem_offset))
#define EX_GROOVE   (CVS2_SAVED + 0x0A)     /* Option's EX GROOVE line: edited grooves can be chosen. The game turns it on as Groove Edit is earned */
#define GROOVE_EDIT (CVS2_SAVED + 0x0D)
#define SEEN        (CVS2_SAVED + 0x1F)     /* 1: Groove Edit's line in the menus, 2: a hidden character's */
#define EXTRA       (CVS2_SAVED + 0x4E)
#define POINTS      (CVS2_SAVED + 0x4F)
#define BOSS        (CVS2_SAVED + 0x50)
#define CHARS       CVS2_CHARS               /* characters 32 to 47, a bit each */
#define HIDDEN      0x6000u                  /* 45 Shin Akuma, 46 God Rugal */

static uint8_t s_ex = 1;                    /* that line while Groove Edit is only unlocked here: on, until the player turns it off */
static struct { uint8_t ex, groove, seen, extra, points, boss; uint32_t chars; } s_real;
static volatile LONG s_on; static int s_ready, s_applied, s_forced = -1;
static CRITICAL_SECTION s_cs; static char s_file[MAX_PATH]; static int (*s_next)(unsigned, long, int);

static void take(void) { s_real.ex = B8(EX_GROOVE); s_real.groove = B8(GROOVE_EDIT); s_real.seen = B8(SEEN); s_real.extra = B8(EXTRA); s_real.points = B8(POINTS); s_real.boss = B8(BOSS); s_real.chars = B32(CHARS) & HIDDEN; }
static void apply(void)
{
    if (s_applied || !s_on || !s_ready) return;
    take();
    if (!s_real.groove) B8(EX_GROOVE) = s_ex;
    B8(GROOVE_EDIT) = B8(EXTRA) = B8(POINTS) = B8(BOSS) = 1; B8(SEEN) |= 3; B32(CHARS) |= HIDDEN;
    s_applied = 1;
}
static void strip(void)
{
    if (!s_applied) return;
    if (!s_real.groove) { s_ex = B8(EX_GROOVE); B8(EX_GROOVE) = s_real.ex; }
    B8(GROOVE_EDIT) = s_real.groove; B8(SEEN) = s_real.seen; B8(EXTRA) = s_real.extra; B8(POINTS) = s_real.points; B8(BOSS) = s_real.boss;
    B32(CHARS) = (B32(CHARS) & ~HIDDEN) | s_real.chars;
    s_applied = 0;
}

/* kind 0: the settings are set up or loaded; 1: they are saved; 2: a win is judged */
void cvs2_unlock_wrap(int kind, void (*original)(void))
{
    uint32_t st, open = 0; uint8_t before = 0, now; int was;
    EnterCriticalSection(&s_cs);
    was = s_applied;
    strip();
    if (kind == 1) cvs2_buttons_saved();
    st = B32(CVS2_STATE);
    if (kind == 2 && was && st) { open = B32(st + 0x168) & HIDDEN; B32(st + 0x168) = (B32(st + 0x168) & ~HIDDEN) | (open & s_real.chars); before = B8(st + 0x176); }
    original();
    if (kind == 0) { s_ready = 1; cvs2_buttons_loaded(); }
    if (kind == 2 && was && st) {
        now = (uint8_t)(B8(st + 0x176) & ~before);          /* earned just now: the game sets these when it shows the message */
        if (now & 1) { B8(GROOVE_EDIT) = B8(EX_GROOVE) = 1; B8(SEEN) |= 1; }
        if (now & 2) { B32(CHARS) |= (1u << ((B8(st + 0x147) - 0x20) & 31)) & HIDDEN; B8(SEEN) |= 2; }
        if (now & 4) B8(BOSS) = 1;
        if (now & 8) B8(EXTRA) = 1;
        if (now & 16) B8(POINTS) = 1;
        B32(st + 0x168) |= open;
    }
    apply();
    LeaveCriticalSection(&s_cs);
}

void cvs2_unlocks_force(int on) { s_forced = on != 0; }     /* a room's rule, for this run (cvs2_room.c, before cvs2_unlock_init) */
int cvs2_unlock_on(void) { return s_on != 0; }
void cvs2_unlock_set(int on)
{
    { extern int cvs2_net_shared(void), cvs2_live_busy(void); if (cvs2_net_shared() || cvs2_live_busy()) return; }   /* both PCs must have the same */
    if (!on != !s_on) {
        EnterCriticalSection(&s_cs);
        s_on = !s_on;
        if (s_on) apply(); else strip();
        LeaveCriticalSection(&s_cs);
        if (s_on) { FILE *f = s_file[0] ? fopen(s_file, "w") : NULL; if (f) { fputs("F9 in the game turns this off\n", f); fclose(f); } }
        else if (s_file[0]) DeleteFileA(s_file);
        fprintf(stderr, "[UNLOCK] everything unlocked: %s\n", s_on ? "on" : "off");
        cvs2_note_refresh();
    }
}
static int key(unsigned vk, long lparam, int down)
{
    if (vk == VK_F9) { if (down && !(lparam & (1L << 30))) cvs2_unlock_set(!s_on); return 1; }
    return s_next ? s_next(vk, lparam, down) : 0;
}
void cvs2_unlock_init(void)                                  /* after the bot's, whose keys come next */
{
    const char *e = getenv("CVS2_UNLOCK_ALL"); extern const char *cvs2_data_dir(void);
    InitializeCriticalSection(&s_cs);
    snprintf(s_file, sizeof s_file, "%s\\unlock_all", cvs2_data_dir());
    s_on = e && *e ? atoi(e) != 0 : s_file[0] && GetFileAttributesA(s_file) != INVALID_FILE_ATTRIBUTES;
    if (s_forced >= 0) s_on = s_forced;
    s_next = xbox_fb_key_hook; xbox_fb_key_hook = key;
    if (s_on) { fprintf(stderr, "[UNLOCK] everything unlocked: on\n"); cvs2_note_refresh(); }
}
