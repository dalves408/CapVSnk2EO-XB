/* cvs2_prompt.c -- which device the player is using, so the button prompts match it (cvs2_ui.c, ui_prompt_text).
 *
 * The last one used wins: a key or a click is the keyboard (PR_KEYS); a button, trigger or stick on a pad is that pad,
 * by its kind (the toolkit's xbox_InputHostType: Xbox, PlayStation 4 or 5, Nintendo). Prompts for what only a pad
 * does (the letter dial, the CONTROLS tab, the on-screen keyboard) use the last pad's kind, Xbox until one is used.
 *
 * The game's process sees the pads and its window's keys (cvs2_prompt_poll, cvs2_prompt_key); the room's window
 * (cvs2_room.c, another process) is told with the pad's state ('p') and sees its own keys.
 * A Retroid handheld's own buttons are Xbox or Retro, as its "Controller style" says, also when that is changed in a game.
 * The F1 menu's "Button icons" keeps them one way for good; CVS2_PROMPTS=keys, xbox, xbox360, ps4, ps5, nintendo, joycon or retro keeps them one way (to look at each).
 *
 * The face buttons can be swapped (the F1 menu's CONTROLS, settings.ini [input] face_swap: 1 A and B, 2 X and Y, 3
 * both), for a pad whose labels sit the other way: the toolkit swaps them as it reads every pad
 * (xbox_InputSetFaceSwap), and the prompts show the button that is pressed for each (ui_face_swap).
 */
#include <windows.h>
#include <xinput.h>
#include <stdlib.h>
#include <stdio.h>
#include "cvs2_ui.h"

extern DWORD xbox_InputHostState(DWORD port, void *state);
extern int   xbox_InputHostType(DWORD port);
extern int   xbox_InputHostModel(DWORD port);
extern void  xbox_InputSetFaceSwap(int bits);
extern const char *cvs2_data_dir(void);

static volatile LONG s_style = -1, s_pad_style = PR_XBOX;
static SRWLOCK s_lock = SRWLOCK_INIT;

static int style_of_port(DWORD port)
{
    switch (xbox_InputHostType(port)) {
    case 2: return PR_PS4;
    case 3: return PR_PS5;
    case 4: return PR_NINTENDO;
    case 5: return PR_RETRO;
    default: return PR_XBOX;
    }
}

/* One kind for everything, whatever is in use: the F1 menu's "Button icons" (settings.ini [input] prompts), or -1. CVS2_PROMPTS goes
 * before it. Read again at most once a second (the room's window is another process). */
static const char *const KIND[] = { "keys", "xbox", "ps4", "ps5", "nintendo", "retro", "xbox360", "joycon" };      /* as PR_..., then the two that are another's, drawn their own way */
static const int KIND_STYLE[] = { PR_KEYS, PR_XBOX, PR_PS4, PR_PS5, PR_NINTENDO, PR_RETRO, PR_XBOX, PR_NINTENDO };
static const signed char ORDER[] = { -1, 0, 1, 6, 2, 3, 4, 7, 5 };                   /* the menu's order: Auto, Keyboard, Xbox, Xbox 360, ... */
static int kind_of(const char *v) { int i; for (i = 0; i < 8; i++) if (v && !_stricmp(v, KIND[i])) return i; return -1; }
static volatile LONG s_forced = -2;
static DWORD s_forced_t;
static int forced_kind(void)
{
    static int env = -2;
    if (env == -2) env = kind_of(getenv("CVS2_PROMPTS"));
    if (env >= 0) return env;
    if (s_forced == -2 || GetTickCount() - s_forced_t > 1000) {
        char ini[MAX_PATH], t[16];
        snprintf(ini, sizeof ini, "%s\\settings.ini", cvs2_data_dir());
        GetPrivateProfileStringA("input", "prompts", "auto", t, sizeof t, ini);
        s_forced_t = GetTickCount();
        InterlockedExchange(&s_forced, kind_of(t));
    }
    return (int)s_forced;
}
static int forced(void) { int k = forced_kind(); return k < 0 ? -1 : KIND_STYLE[k]; }
int cvs2_prompt_forced(void) { int i, k = forced_kind(); for (i = 0; i < 9; i++) if (ORDER[i] == k) return i; return 0; }
void cvs2_prompt_force(int v)
{
    char ini[MAX_PATH];
    if (v < 0 || v > 8) v = 0;
    v = ORDER[v];
    snprintf(ini, sizeof ini, "%s\\settings.ini", cvs2_data_dir());
    WritePrivateProfileStringA("input", "prompts", v >= 0 ? KIND[v] : "auto", ini);
    s_forced_t = GetTickCount();
    InterlockedExchange(&s_forced, v);
}
/* The face buttons' swap: read again at most once a second (the room's window is another process). */
static volatile LONG s_swap = -1;
static DWORD s_swap_t;
int cvs2_face_swap(void)
{
    if (s_swap < 0 || GetTickCount() - s_swap_t > 1000) {
        char ini[MAX_PATH];
        int v;
        snprintf(ini, sizeof ini, "%s\\settings.ini", cvs2_data_dir());
        v = (int)GetPrivateProfileIntA("input", "face_swap", 0, ini) & 3;
        s_swap_t = GetTickCount();
        InterlockedExchange(&s_swap, v);
    }
    ui_face_swap = (int)s_swap;
    return (int)s_swap;
}
void cvs2_face_swap_set(int v)
{
    char ini[MAX_PATH], t[4];
    v &= 3;
    snprintf(ini, sizeof ini, "%s\\settings.ini", cvs2_data_dir());
    snprintf(t, sizeof t, "%d", v);
    WritePrivateProfileStringA("input", "face_swap", t, ini);
    InterlockedExchange(&s_swap, v);
    s_swap_t = GetTickCount();
    ui_face_swap = v;
    xbox_InputSetFaceSwap(v);
}

/* 1: that pad is an Xbox 360 one, or Joy-Cons. The pad used last, or the one chosen. */
static volatile LONG s_model;
int cvs2_prompt_model(void) { int k = forced_kind(); return k > PR_KEYS ? k >= 6 : (int)s_model; }
static void model_now(void) { ui_pad_model = cvs2_prompt_model(); }
int cvs2_prompt_style(void) { cvs2_face_swap(); model_now(); return forced() >= 0 ? forced() : s_style < 0 ? PR_KEYS : (int)s_style; }
int cvs2_prompt_pad_style(void) { cvs2_face_swap(); model_now(); return forced() > PR_KEYS ? forced() : (int)s_pad_style; }
void cvs2_prompt_set(int style)
{
    if (style < PR_KEYS || style > PR_RETRO) return;
    InterlockedExchange(&s_style, style);
    if (style != PR_KEYS) InterlockedExchange(&s_pad_style, style);
}
static volatile LONG s_typed;                 /* a key was pressed: the keyboard is really in use */
/* The game's own icons: the same, but on a phone or tablet nobody has typed on, an Xbox pad's (its touch buttons are named so). */
int cvs2_prompt_icon_style(void)
{
    int st = cvs2_prompt_style();
#ifdef __ANDROID__
    if (st == PR_KEYS && forced() < 0 && !s_typed) return cvs2_prompt_pad_style();
#endif
    return st;
}
void cvs2_prompt_key(void) { s_typed = 1; if (s_style != PR_KEYS) InterlockedExchange(&s_style, PR_KEYS); }
/* A click. On Android it is a finger: that says nothing about a keyboard, so the prompts stay with the pad in use. */
void cvs2_prompt_vk(unsigned vk)              /* a key: there F1 and F2 are the on-screen MENU and ROOM buttons */
{
#ifdef __ANDROID__
    if (vk == VK_F1 || vk == VK_F2) return;
#endif
    (void)vk;
    cvs2_prompt_key();
}
void cvs2_prompt_click(void)
{
#ifndef __ANDROID__
    cvs2_prompt_key();
#endif
}

/* What is pressed on a pad, as bits: buttons, the triggers, the sticks pushed well over. */
static DWORD pressed(const XINPUT_STATE *st)
{
    const XINPUT_GAMEPAD *g = &st->Gamepad;
    DWORD b = g->wButtons;
    if (g->bLeftTrigger > 100) b |= 1u << 16;
    if (g->bRightTrigger > 100) b |= 1u << 17;
    if (g->sThumbLX < -20000) b |= 1u << 18;
    if (g->sThumbLX > 20000) b |= 1u << 19;
    if (g->sThumbLY < -20000) b |= 1u << 20;
    if (g->sThumbLY > 20000) b |= 1u << 21;
    if (g->sThumbRX < -20000 || g->sThumbRX > 20000 || g->sThumbRY < -20000 || g->sThumbRY > 20000) b |= 1u << 22;
    return b;
}

/* The game's process, often (the pad poll, the F1 menu's tick): a pad that has just been pressed becomes the one the
 * prompts show. The first time, the first pad there is (or the keyboard, with none). */
void cvs2_prompt_poll(void)
{
    static DWORD prev[4];
    static int kind[4];
    static int first = 1;
    DWORD p;
    AcquireSRWLockExclusive(&s_lock);
    if (first) xbox_InputSetFaceSwap(cvs2_face_swap());   /* the game's process: the pads read swapped from the start */
    for (p = 0; p < 4; p++) {
        XINPUT_STATE st;
        DWORD b = 0;
        if (xbox_InputHostState(p, &st) == ERROR_SUCCESS) {
            b = pressed(&st);
            if (first ? s_style < 0 : (b & ~prev[p]) != 0) { InterlockedExchange(&s_model, xbox_InputHostModel(p)); cvs2_prompt_set(style_of_port(p)); }
            {   /* the same buttons, now of another kind (the Retroid's "Controller style") */
                int k = style_of_port(p), was = kind[p];
                kind[p] = k;
                if (!was && !first && !s_typed && s_style == PR_KEYS) { InterlockedExchange(&s_model, xbox_InputHostModel(p)); cvs2_prompt_set(k); }   /* it turned up after the start */
                if (was != k && was && (k == PR_RETRO || was == PR_RETRO) && s_pad_style == was) {
                    if (s_style == PR_KEYS) InterlockedExchange(&s_pad_style, k); else cvs2_prompt_set(k);
                }
            }
        } else kind[p] = 0;
        prev[p] = b;
    }
    if (first && s_style < 0) InterlockedExchange(&s_style, PR_KEYS);
    first = 0;
    ReleaseSRWLockExclusive(&s_lock);
}
