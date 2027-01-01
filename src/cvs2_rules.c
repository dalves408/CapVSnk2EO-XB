/* cvs2_rules.c -- "Fight rules": which version of the game a fight plays like, Dreamcast (the default) or Xbox EO.
 *
 * All 48 fighters' attack and animation files are the same bytes on the Dreamcast disc and in this game: everything EO changed is in the
 * program. The changes that matter in a fight were found by running both programs' routines on the same situations (work/dc, docs/RULES.md), and
 * scripts/patch_gen.py puts a question to cvs2_dc_rules() at each of them. The numbers in tables (life, S groove's charge) are written here.
 *
 * settings.ini [game] eo_rules: 0 Dreamcast, 1 Xbox EO. A room's rule counts for everyone in it (--eo, cvs2_room.c); in a direct match both games must
 * have the same (cvs2_netplay.c); a saved match plays by the rules it was fought with (cvs2_replay.c). On Xbox Live (Insignia) it is always EO:
 * the other side may be a real console. The rules never change inside a match: a change waits until the fight is over. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "cvs2_region.h"
#include "cvs2_settings.h"
extern ptrdiff_t g_xbox_mem_offset;
#define GPTR(a) ((uint8_t *)((uintptr_t)(uint32_t)(a) + g_xbox_mem_offset))

static int s_eo = 0, s_forced = -1, s_replay = -1, s_dc = 0;     /* the setting; the room's; the saved match's; in force now */

#ifdef CVS2_DC_RULES                                             /* the USA version only: the places are known there */
static const struct { uint32_t at; uint16_t n; uint8_t dc[16]; } T[] = {
    { CVS2_T_CHARGE, 16, { 4, 4, 4, 3, 3, 3, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1 } },          /* S groove's charge: frames to each point */
    { CVS2_T_CHARGE + 16, 16, { 6, 6, 6, 5, 5, 5, 4, 4, 4, 3, 3, 3, 2, 2, 2, 1 } },      /* and with little life left */
};
static const struct { uint8_t who; int16_t life; } LIFE[] = {    /* the eight whose life EO changed */
    { 3, 14400 }, { 7, 14800 }, { 9, 14800 }, { 10, 14400 }, { 33, 14800 }, { 37, 13600 }, { 43, 14000 }, { 44, 13200 },
};
static uint8_t s_keep[2][16]; static int16_t s_life[8]; static int s_kept;
static void tables(int dc)
{
    int i;
    if (!s_kept) {
        for (i = 0; i < 2; i++) memcpy(s_keep[i], GPTR(T[i].at), 16);
        for (i = 0; i < 8; i++) memcpy(&s_life[i], GPTR(CVS2_T_LIFE + LIFE[i].who * 2u), 2);
        s_kept = 1;
    }
    for (i = 0; i < 2; i++) memcpy(GPTR(T[i].at), dc ? T[i].dc : s_keep[i], 16);
    for (i = 0; i < 8; i++) memcpy(GPTR(CVS2_T_LIFE + LIFE[i].who * 2u), dc ? &LIFE[i].life : &s_life[i], 2);
}
#endif

/* On Xbox Live, or on the way there. A lobby can be quiet for a while, and a match after it must still be EO: so once Live was heard of, it counts
 * until the game is back at its title or main menu with Live silent. CVS2_RULES_LIVETEST=<from>-<to>: as if Live were busy in those seconds. */
static int s_live;
static void live_look(int menu)
{
    extern int cvs2_live_busy(void); static int a = -1, b; static DWORD t0; int busy = cvs2_live_busy();
    if (a < 0) { const char *e = getenv("CVS2_RULES_LIVETEST"); a = b = 0; t0 = GetTickCount(); if (e) sscanf(e, "%d-%d", &a, &b); }
    if (b) { int s = (int)((GetTickCount() - t0) / 1000); busy |= s >= a && s < b; }
    if (busy) s_live = 1; else if (menu) s_live = 0;
}
int cvs2_rules_wanted(void)                                      /* 1: Dreamcast */
{
#ifdef CVS2_DC_RULES
    if (s_live) return 0;
    if (s_replay >= 0) return s_replay;
    if (s_forced >= 0) return !s_forced;
    return !s_eo;
#else
    return 0;
#endif
}
int  cvs2_dc_rules(void) { return s_dc; }
int  cvs2_eo_rules_on(void) { return s_forced >= 0 ? s_forced : s_eo; }
void cvs2_rules_force(int eo) { s_forced = eo < 0 ? -1 : eo != 0; }              /* a room's rule, for this run */
void cvs2_rules_replay(int dc) { s_replay = dc < 0 ? -1 : dc != 0; }             /* a saved match's, while it plays */
void cvs2_eo_rules_set(int on)
{
    extern int cvs2_net_shared(void), cvs2_live_busy(void);
    if (cvs2_net_shared() || cvs2_live_busy()) return;           /* both PCs must have the same */
    s_eo = on != 0; cvs2_ini_put("game", "eo_rules", s_eo);
}

/* Once a frame, before the game's own work (cvs2_frame.c). in_match: from the versus screen to the result; menu: the title or the main menu. */
void cvs2_rules_frame(int in_match, int menu)
{
    int w;
    live_look(menu);
    if (in_match || (w = cvs2_rules_wanted()) == s_dc) return;
#ifdef CVS2_DC_RULES
    tables(w);
#endif
    s_dc = w;
    fprintf(stderr, "[RULES] fights play by the %s rules now\n", w ? "Dreamcast" : "Xbox EO");
}
void cvs2_rules_init(void)
{
    const char *e = getenv("CVS2_EO_RULES");
    s_eo = cvs2_ini_int("game", "eo_rules", 0) != 0;
    if (e && *e) s_forced = atoi(e) != 0;                        /* for one run (tests) */
}
