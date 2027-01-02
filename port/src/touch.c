/* touch.c - the controls on a touch screen: a stick for eight directions, the six buttons the game plays with in the
 * arcade's two rows, START, BACK and MENU (F1), and ROOM while a room's panel is hidden (F2). They come when the screen is touched, or when there is no controller, and
 * go when a controller is used. What they press is part of the first pad (input/sdl3_pad.h).
 * In a fight with EO-ISM, the game's default controls, the stick is the left stick. There the game has one button for punches and one for
 * kicks and goes by how hard it is pressed, which glass cannot tell: where the six buttons are stand LP MP HP and LK MK HK, each its own
 * strength. Above them a second stick for the special moves (the right stick), and ROLL (X) beside it.
 * The menu can turn them off (Android): then a touch only brings MENU (and ROOM), which fade away again.
 * CVS2_TOUCH=1 shows them always, 0 never.
 * The player can arrange them (port_touch_edit, the menu's "Edit touch controls"): move, size, remove and add, held
 * upright and sideways apart, with a page for AC-ISM's and one for EO-ISM's. There one special move can also be a button of its own (SP, an
 * arrow for the second stick's way), instead of the stick or beside it. Kept in settings.ini, [touch_wide] and [touch_tall]: the middle in 1/10000 of the controls'
 * place (or -), the size in percent of the usual one, 1 when it is there. */
#include <windows.h>
#include <SDL3/SDL.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "input/sdl3_pad.h"
#include "cvs2_ui.h"
#include "touch.h"
#include "share.h"
#include "port_user.h"

enum { STICK, BX, BY, RT, BA, BB, LT, LB, RB, START, BACK, MENU, ROOM, N, RS = N, ROLL, LP, MP, HP, LK, MK, HK, SP, NN = SP + 8 };     /* from RS on: EO-ISM's, by themselves placed by the six buttons they replace; SP: one special move each, the second stick's ways from right round over up */
static const struct { const char *name; WORD bit; COLORREF c; } K[N] = {
    { "", 0, RGB(235, 238, 250) },
    { "X", XINPUT_GAMEPAD_X, RGB(70, 130, 255) }, { "Y", XINPUT_GAMEPAD_Y, RGB(255, 205, 40) }, { "RT", 0, RGB(235, 238, 250) },
    { "A", XINPUT_GAMEPAD_A, RGB(70, 205, 90) }, { "B", XINPUT_GAMEPAD_B, RGB(240, 65, 65) }, { "LT", 0, RGB(235, 238, 250) },
    { "LB", XINPUT_GAMEPAD_LEFT_SHOULDER, RGB(235, 238, 250) }, { "RB", XINPUT_GAMEPAD_RIGHT_SHOULDER, RGB(235, 238, 250) },
    { "START", XINPUT_GAMEPAD_START, RGB(235, 238, 250) }, { "BACK", XINPUT_GAMEPAD_BACK, RGB(235, 238, 250) }, { "MENU", 0, RGB(255, 225, 40) }, { "ROOM", 0, RGB(120, 160, 255) },
};
typedef struct { int x, y, w, h; uint32_t version; uint32_t *px[2]; } Ctl;     /* its picture let go and pressed */
static Ctl s_c[NN], s_knob, s_knob2;
typedef struct { int x, y, pct, on; } Own;              /* the player's own place for one; x OWN_NOT: the usual one */
#define OWN_NOT 1000000
enum { HIT_LIGHT = 96, HIT_MEDIUM = 176 };              /* how far a trigger is pressed, middle of the game's steps: from 64 light, 128 medium, 230 heavy */
static Own s_own[2][NN];
static const signed char WAY_X[8] = { 1, 1, 0, -1, -1, -1, 0, 1 }, WAY_Y[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
static const char *const OWN_KEY[NN] = { "stick", "x", "y", "rt", "a", "b", "lt", "lb", "rb", "start", "back", "menu", "room",
    "special", "roll", "lp", "mp", "hp", "lk", "mk", "hk", "special_right", "special_up_right", "special_up", "special_up_left", "special_left", "special_down_left", "special_down", "special_down_right" };
static int s_ready, s_tall, s_bx, s_by, s_bw, s_bh;     /* laid out once; held upright; where a control may be */
static SDL_Rect s_usual[NN], s_at;                       /* the usual places, and the place they are measured in */
/* the editor */
enum { T_SMALL, T_BIG, T_REMOVE, T_RESET, T_DONE, T_HINT, T_AC, T_EO, TOOLS };
enum { ID_TOOL = 200, ID_CHIP = 210, ID_DIM = 250 };
static _Atomic int s_edit_want;
static int s_edit, s_edit_eo, s_edit_room, s_sel = -1, s_drag = -1, s_moved, s_px, s_py, s_ew, s_eh;     /* s_drag: a control, or NN: the tools */
static struct { uint64_t id; int on, x, y; } s_e[2];
static float s_pinch;
static int s_pinch_pct;
static Uint64 s_sure;                                   /* RESET was tapped once */
static Ctl s_tool[TOOLS], s_chip[NN];
static int s_tool_sel = -2, s_tool_sure = -1;
static struct { uint64_t id; int k, on; } s_f[10];
static int s_show, s_down[NN], s_kx, s_ky, s_ax, s_ay, s_aw, s_ah, s_room, s_changed;
static float s_sx, s_sy;                                /* the stick's finger from its middle, in radii */
static float s_rx, s_ry;                                /* the second stick's */
static _Atomic int s_eo_game; static int s_eo;          /* what the game says; bit 1 as the controls are now */
void port_touch_eo(int eo) { Share *g = port_share_game(); if (g) g->eo = (uint32_t)eo; else s_eo_game = eo; }
static int eo_now(void) { Share *s = port_share_room(); return s ? (int)s->eo : s_eo_game; }
static uint32_t s_ver;
static Uint64 s_touched;
static _Atomic int s_want = -1;                         /* the menu's setting; -1: not read yet */
static int s_full, s_lay_full = -1;                     /* all the controls, not only MENU */
static float s_fade;                                    /* how much of MENU and ROOM shows when they come alone */

extern const char *cvs2_data_dir(void);
static void ini_path(char *o, size_t n) { snprintf(o, n, "%s\\settings.ini", cvs2_data_dir()); }
int port_touch_setting(void)
{
    if (s_want < 0) { char p[MAX_PATH]; ini_path(p, sizeof p); s_want = GetPrivateProfileIntA("input", "touch_controls", 1, p) != 0; }
    return s_want;
}
void port_touch_set(int on)
{
    char p[MAX_PATH];
    s_want = on != 0;
    ini_path(p, sizeof p);
    WritePrivateProfileStringA("input", "touch_controls", on ? "1" : "0", p);
}
int port_touch_controls(void) { return s_show && s_full; }

/* on: -1, the six strengths until the player changes one: there when the button whose place they take is */
static void own_usual(int t, int i) { Own o = { OWN_NOT, OWN_NOT, 100, i >= LP && i <= HK ? -1 : i != LB && i != RB && i < SP }; s_own[t][i] = o; }
static void own_load(void)
{
    char p[MAX_PATH], v[64];
    int t, i;
    ini_path(p, sizeof p);
    for (t = 0; t < 2; t++) {
        for (i = 0; i < NN; i++) {
            Own o;
            own_usual(t, i); o = s_own[t][i];
            GetPrivateProfileStringA(t ? "touch_tall" : "touch_wide", OWN_KEY[i], "", v, sizeof v, p);
            if (sscanf(v, "%d,%d,%d,%d", &o.x, &o.y, &o.pct, &o.on) != 4 && (o.x = o.y = OWN_NOT, sscanf(v, "-,%d,%d", &o.pct, &o.on) != 2)) continue;
            if (o.pct < 40 || o.pct > 300) o.pct = 100;
            o.on = o.on < 0 && i >= LP && i <= HK ? -1 : o.on != 0 || i == MENU || i == ROOM;
            s_own[t][i] = o;
        }
    }
}
static void own_save(int i)
{
    char p[MAX_PATH], v[64];
    Own *o = &s_own[s_tall][i];
    if (o->on < 0 && (o->x != OWN_NOT || o->pct != 100)) o->on = 1;
    ini_path(p, sizeof p);
    if (o->x == OWN_NOT) snprintf(v, sizeof v, "-,%d,%d", o->pct, o->on); else snprintf(v, sizeof v, "%d,%d,%d,%d", o->x, o->y, o->pct, o->on);
    WritePrivateProfileStringA(s_tall ? "touch_tall" : "touch_wide", OWN_KEY[i], v, p);
}
/* The menu, here or in a room's game (that one asks through the shared memory). */
int port_touch_editing(void) { Share *g = port_share_game(); return g ? g->edit != 0 : s_edit || s_edit_want; }
void port_touch_edit(void) { Share *g = port_share_game(); port_touch_set(1); if (g) { g->edit = 1; port_share_wake(g); } else s_edit_want = 1; }

static float cover(float d) { return d <= -0.5f ? 1.0f : d >= 0.5f ? 0.0f : 0.5f - d; }

/* A rounded shape with a ring in the control's colour and its name, premultiplied. cross: 1 the stick's arrows, 2 the editor's buttons (darker),
 * 3 the second stick's; and ARROW(way): one arrow, beside the name if there is one. */
#define ARROW(d) (16 | (d) << 5)
static uint32_t *paint(int w, int h, const char *name, COLORREF c, int on, int cross)
{
    uint32_t *o = (uint32_t *)malloc((size_t)w * (size_t)h * 4), *t = NULL;
    BITMAPINFO bi;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bm;
    UiFonts f;
    RECT r;
    float R = (float)(w < h ? w : h) / 2 - 1, ring = R * 0.09f < 2 ? 2 : R * 0.09f;
    int x, y, way = cross & 16 ? cross >> 5 & 7 : -1, off = way >= 0 && name[0] ? w / 6 : 0;
    cross &= 15;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&t, NULL, 0);
    if (!o || !bm) { DeleteDC(dc); return o; }
    SelectObject(dc, bm);
    memset(t, 0, (size_t)w * (size_t)h * 4);
    if (name[0]) {
        float k = (float)h / (w > h * 3 / 2 ? 34.0f : 46.0f); SIZE z; HGDIOBJ of; int room = w > h * 3 / 2 ? w - h * 7 / 10 : w * 9 / 10;
        ui_fonts_make(&f, k); of = SelectObject(dc, f.head); ui_extent(dc, name, -1, &z); SelectObject(dc, of);
        if (z.cx > room) { ui_fonts_free(&f); ui_fonts_make(&f, k * (float)room / (float)z.cx); }          /* a long word: inside the ring */
        SetRect(&r, -off, 0, w - off, h); ui_text(dc, f.head, RGB(255, 255, 255), &r, name, DT_CENTER | DT_VCENTER | DT_SINGLELINE); ui_fonts_free(&f); }
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        float px = (float)x + 0.5f - (float)w / 2, py = (float)y + 0.5f - (float)h / 2, qx = fabsf(px) - ((float)w / 2 - 1 - R), qy = fabsf(py) - ((float)h / 2 - 1 - R);
        float d = sqrtf((qx > 0 ? qx * qx : 0) + (qy > 0 ? qy * qy : 0)) - R, in = cover(d), edge = in - cover(d + ring);
        float txt = (float)(t[y * w + x] >> 8 & 255) / 255, base = cross == 2 ? 0.86f : on ? 0.62f : 0.30f, a, cr, cg, cb;
        if (cross & 1) { float u = fabsf(px) / R, v = fabsf(py) / R, m = u > v ? u : v, l = u > v ? v : u; if (m > 0.62f && m < 0.86f && l < (0.86f - m)) txt = 0.8f; }
        if (cross == 3) { float u = fabsf(px) / R - 0.53f, v = fabsf(py) / R - 0.53f; u = cover((sqrtf(u * u + v * v) - 0.07f) * R); if (u > 0) txt = u * 0.8f; }      /* the diagonals */
        if (way >= 0) {                                 /* along the arrow and across it, its length 1.1 R */
            float l = WAY_X[way] && WAY_Y[way] ? 0.70710678f : 1, dx = (float)WAY_X[way] * l, dy = -(float)WAY_Y[way] * l, ax = px - (float)off, u = (ax * dx + py * dy) / R, v = fabsf(py * dx - ax * dy) / R, a1, a2;
            a1 = cover((v - 0.11f > fabsf(u + 0.22f) - 0.33f ? v - 0.11f : fabsf(u + 0.22f) - 0.33f) * R);
            a2 = cover((-(u - 0.04f) > (v - (0.56f - u) * 0.8f) * 0.78f ? -(u - 0.04f) : (v - (0.56f - u) * 0.8f) * 0.78f) * R);
            if (a2 > a1) a1 = a2;
            if (a1 > txt) txt = a1;
        }
        cr = on ? GetRValue(c) * 0.75f : 14; cg = on ? GetGValue(c) * 0.75f : 18; cb = on ? GetBValue(c) * 0.75f : 48;
        a = in * base; cr *= a; cg *= a; cb *= a;
        cr = cr * (1 - edge) + GetRValue(c) * edge * 0.9f; cg = cg * (1 - edge) + GetGValue(c) * edge * 0.9f; cb = cb * (1 - edge) + GetBValue(c) * edge * 0.9f; a = a * (1 - edge) + edge * 0.9f;
        cr = cr * (1 - txt) + 255 * txt * 0.95f; cg = cg * (1 - txt) + 255 * txt * 0.95f; cb = cb * (1 - txt) + 255 * txt * 0.95f; a = a * (1 - txt) + txt * 0.95f;
        o[y * w + x] = (uint32_t)(a * 255 + 0.5f) << 24 | (uint32_t)(cr + 0.5f) << 16 | (uint32_t)(cg + 0.5f) << 8 | (uint32_t)(cb + 0.5f);
    }
    DeleteDC(dc); DeleteObject(bm);
    return o;
}
static void place(int k, int x, int y, int w, int h) { SDL_Rect r = { x, y, w, h }; s_usual[k] = r; }
static int room_hidden(void)
{
    extern int cvs2_panel_hidden(void);
    return cvs2_panel_hidden();
}
int port_touch_shown(void) { return s_show; }
static int strip_of(int W, int H) { int a = W * 40 / 100, b = H * 28 / 100; return W >= H ? 0 : a < b ? a : b; }
#ifdef __ANDROID__
int port_touch_strip(int W, int H) { return strip_of(W, H); }
#else
int port_touch_strip(int W, int H) { static int on = -1; if (on < 0) on = getenv("CVS2_TOUCH_STRIP") != NULL; return on ? strip_of(W, H) : 0; }       /* (tests: a phone held upright) */
#endif
static void unpaint(Ctl *c) { int j; for (j = 0; j < 2; j++) { free(c->px[j]); c->px[j] = NULL; } }
/* EO-ISM's strengths, each with the button whose place it has until the player gives it one (the same order as the arcade's) */
static const struct { const char *name; int over; COLORREF c; BYTE press; } HIT[6] = {
    { "LP", BX, RGB(70, 130, 255), HIT_LIGHT }, { "MP", BY, RGB(255, 205, 40), HIT_MEDIUM }, { "HP", RT, RGB(240, 65, 65), 255 },
    { "LK", BA, RGB(70, 130, 255), HIT_LIGHT }, { "MK", BB, RGB(255, 205, 40), HIT_MEDIUM }, { "HK", LT, RGB(240, 65, 65), 255 },
};
#define ORANGE RGB(255, 150, 40)
static const char *name_of(int i) { return i < N ? K[i].name : i == ROLL ? "ROLL" : i >= LP && i <= HK ? HIT[i - LP].name : ""; }
static COLORREF color_of(int i) { return i < N ? K[i].c : i == ROLL ? RGB(70, 205, 90) : i >= LP && i <= HK ? HIT[i - LP].c : ORANGE; }
static int shape_of(int i) { return i == STICK ? 1 : i == RS ? 3 : i >= SP ? ARROW(i - SP) : 0; }
static int shown(int i)
{
    int k, on = s_own[s_tall][i].on;
    if (on >= 0) return on;
    if (s_own[s_tall][HIT[i - LP].over].on) return 1;
    for (k = 0; k < 6; k++) if (s_own[s_tall][HIT[k].over].on) return 0;
    return 1;                                           /* all six taken away: theirs are there all the same */
}
/* One control where it belongs now: the usual place or the player's, inside what it may use; pictures only when its size changed. */
static void settle(int i)
{
    const Own *o = &s_own[s_tall][i];
    Ctl *c = &s_c[i];
    int w = s_usual[i].w * o->pct / 100, h = s_usual[i].h * o->pct / 100, cx = s_usual[i].x + s_usual[i].w / 2, cy = s_usual[i].y + s_usual[i].h / 2;
    if (!shown(i)) { unpaint(c); c->w = c->h = 0; return; }
    if (o->x != OWN_NOT) { cx = s_at.x + (int)lroundf((float)o->x * (float)s_at.w / 10000); cy = s_at.y + (int)lroundf((float)o->y * (float)s_at.h / 10000); }   /* to the nearest, here and where it is kept: rounded down, a control crept up and left as it was dragged (GitHub issue 6) */
    if (w > s_bw) w = s_bw;
    if (h > s_bh) h = s_bh;
    if (w < 12) w = 12;
    if (h < 12) h = 12;
    if (o->x != OWN_NOT || o->pct != 100) {
        if (cx - w / 2 < s_bx) cx = s_bx + w / 2;
        if (cy - h / 2 < s_by) cy = s_by + h / 2;
        if (cx - w / 2 + w > s_bx + s_bw) cx = s_bx + s_bw - w + w / 2;
        if (cy - h / 2 + h > s_by + s_bh) cy = s_by + s_bh - h + h / 2;
    }
    c->x = cx - w / 2; c->y = cy - h / 2;
    if (c->w == w && c->h == h && c->px[0]) return;
    unpaint(c);
    c->w = w; c->h = h;
    c->px[0] = paint(w, h, name_of(i), color_of(i), 0, shape_of(i)); c->px[1] = paint(w, h, name_of(i), color_of(i), 1, shape_of(i));
    c->version = ++s_ver * 2;
    if (i == STICK || i == RS) {
        Ctl *n = i == RS ? &s_knob2 : &s_knob;
        n->w = n->h = w * 36 / 100 > 4 ? w * 36 / 100 : 4;
        free(n->px[0]); n->px[0] = paint(n->w, n->h, "", color_of(i), 1, 0); n->version = ++s_ver;
    }
}
/* EO-ISM's usual places: the six strengths exactly where the player has the six buttons, the second stick above them, or beside them where
 * there is no room, and ROLL next to the stick. */
static void eo_place(int i, int x, int y, int w, int h)      /* its usual place, kept inside what it may use */
{
    if (x + w > s_bx + s_bw) x = s_bx + s_bw - w;
    if (y + h > s_by + s_bh) y = s_by + s_bh - h;
    place(i, x < s_bx ? s_bx : x, y < s_by ? s_by : y, w, h);
}
static void settle_eo(void)
{
    int i, none = 1, x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1, s, w, h, g, top, x, y, lim = s_at.w < s_at.h ? s_at.w : s_at.h;
    for (i = 0; i < 6; i++) if (s_c[HIT[i].over].w) none = 0;           /* all taken away: their usual places */
    for (i = 0; i < 6; i++) {
        const Ctl *c = &s_c[HIT[i].over]; SDL_Rect r = s_usual[HIT[i].over];
        if (c->w) { r.x = c->x; r.y = c->y; r.w = c->w; r.h = c->h; }
        eo_place(LP + i, r.x, r.y, r.w, r.h);
        if (!none && !c->w) continue;
        if (r.x < x0) x0 = r.x;
        if (r.y < y0) y0 = r.y;
        if (r.x + r.w > x1) x1 = r.x + r.w;
        if (r.y + r.h > y1) y1 = r.y + r.h;
    }
    g = lim * 2 / 100;
    if (s_tall) lim = s_at.h * 9 / 4;                   /* upright the place is a low strip: as layout() */
    top = s_by + g;                                     /* under MENU and ROOM where they are above the buttons */
    for (i = MENU; i <= ROOM; i++) if (s_c[i].w && (i == MENU || s_room) && s_c[i].x + s_c[i].w > x0 - g && s_c[i].x < x1 && s_c[i].y + s_c[i].h < y0 && s_c[i].y + s_c[i].h + g > top) top = s_c[i].y + s_c[i].h + g;
    s = lim * 34 / 100;
    if (s > y0 - g - top) s = y0 - g - top;
    if (s >= lim * 22 / 100) { x = x1 - s; y = y0 - g - s; }            /* above, at the edge: off the picture where it can be */
    else {                                              /* left of them, its middle as high as theirs */
        s = lim * 30 / 100; x = x0 - g - s; y = (y0 + y1 - s) / 2;
        if (x < s_bx) { x = s_bx; y = y0 - g - s; }
    }
    if (s < 48) s = 48;
    eo_place(RS, x, y, s, s); x = s_usual[RS].x; y = s_usual[RS].y;
    h = s * 24 / 100; w = h * 22 / 10;
    eo_place(ROLL, x - g - w >= s_bx ? x - g - w : x + s + g, y + s - h, w, h);
    if (shown(RS)) x = x - 3 * g - w - s < s_bx ? s_bx : x - 3 * g - w - s;     /* single special moves, in a ring: where the second stick was, or beside it and ROLL */
    h = s * 32 / 100;
    for (i = 0; i < 8; i++) eo_place(SP + i, x + (int)((float)s * (0.5f + 0.36f * (float)WAY_X[i])) - h / 2, y + (int)((float)s * (0.5f - 0.36f * (float)WAY_Y[i])) - h / 2, h, h);
    for (i = RS; i < NN; i++) settle(i);
}
static int hidden_eo(int i) { return s_eo ? i >= BX && i <= RB : i >= RS; }
static int is_button(int i) { return (i > STICK && i < START) || i >= LP; }
static void layout(int x, int y, int w, int h, int strip, int W, int H)
{
    int i, b = h * 17 / 100, g = b * 12 / 100, m = h * 4 / 100, bx, by, s = h * 42 / 100, th = h * 7 / 100, tw = th * 22 / 10;
    if (strip) { int u = h * 5 / 2; b = u * 13 / 100; s = u * 34 / 100; g = b * 11 / 100; m = u * 3 / 100; }
    else if (w < h * 3 / 2) { b = b * 85 / 100; s = s * 80 / 100; g = b * 12 / 100; }        /* a narrow place: a room with its panel */
    if (!s_full) th = (w < h ? w : h) * 9 / 100, tw = th * 22 / 10;       /* MENU alone */
    if (b < 16) b = 16;
    if (!s_ready) { own_load(); s_ready = 1; }
    s_tall = strip != 0; s_at.x = x; s_at.y = y; s_at.w = w; s_at.h = h;
    if (port_ui_root()) s_bx = x, s_by = y, s_bw = w, s_bh = h; else s_bx = s_by = 0, s_bw = W, s_bh = H;     /* a room's panel stays free */
    s_ax = x; s_ay = y; s_aw = w; s_ah = h; s_room = room_hidden(); s_lay_full = s_full;
    place(STICK, x + m, strip ? y + (h - s) / 2 : y + h - m - s, s, s);
    bx = x + w - m - 3 * b - 2 * g; by = strip ? y + (h - 2 * b - g + b * 18 / 100) / 2 : y + h - m - 2 * b - g;
    for (i = 0; i < 6; i++) place(BX + i, bx + (i % 3) * (b + g), by + (i / 3) * (b + g) - (i % 3 == 0 ? 0 : b * 18 / 100), b, b);
    place(LB, bx, by - b - g - b * 18 / 100, b, b);                     /* there when the player adds them */
    place(RB, bx + b + g, by - b - g - b * 18 / 100, b, b);
    i = bx - (x + m + s);                               /* the room between the stick and the buttons */
    if (strip) {                                        /* a column there */
        int c = x + m + s + i / 2, d;
        tw = i - 2 * g; if (tw > b * 13 / 10) tw = b * 13 / 10;
        th = tw * 36 / 100; d = (h - 2 * m - 4 * th) / 3; if (d > th) d = th;
        for (i = 0; i < 4; i++) {
            static const int O[4] = { MENU, BACK, START, ROOM };
            int n = s_room ? 4 : 3;
            place(O[i], c - tw / 2, y + (h - n * th - (n - 1) * d) / 2 + i * (th + d), tw, th);
        }
    } else {
        int c = x + m + s + i / 2;
        if (2 * tw + 4 * g > i) { tw = (i - 4 * g) / 2; if (tw < th) tw = th; }
        place(BACK, c - tw - g, y + h - m - th, tw, th);
        place(START, c + g, y + h - m - th, tw, th);
        tw = th * 22 / 10;
        place(MENU, x + w - m - tw, y + m, tw, th);
        place(ROOM, x + w - m - 2 * tw - 2 * g, y + m, tw, th);
    }
    for (i = 0; i < N; i++) settle(i);
    settle_eo();
}

static void pad_out(void)
{
    XINPUT_GAMEPAD g;
    int i;
    memset(&g, 0, sizeof g);
    for (i = BX; i < N; i++) if (s_down[i]) g.wButtons |= K[i].bit;
    if (s_down[RT]) g.bRightTrigger = 255;
    if (s_down[LT]) g.bLeftTrigger = 255;
    for (i = 0; i < 6; i++) if (s_down[LP + i]) { BYTE *t = i < 3 ? &g.bRightTrigger : &g.bLeftTrigger; if (HIT[i].press > *t) *t = HIT[i].press; }
    if (s_down[STICK] && s_sx * s_sx + s_sy * s_sy > 0.05f) {           /* eight ways, each an eighth of the round */
        int d = (int)floorf(atan2f(-s_sy, s_sx) * 4.0f / 3.14159265f + 0.5f) & 7;
        static const WORD W8[8] = { XINPUT_GAMEPAD_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_LEFT,
            XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_RIGHT };
        g.wButtons |= W8[d];
        if (eo_now() & 1) {
            g.sThumbLX = (SHORT)(32767 * (!!(W8[d] & XINPUT_GAMEPAD_DPAD_RIGHT) - !!(W8[d] & XINPUT_GAMEPAD_DPAD_LEFT)));
            g.sThumbLY = (SHORT)(32767 * (!!(W8[d] & XINPUT_GAMEPAD_DPAD_UP) - !!(W8[d] & XINPUT_GAMEPAD_DPAD_DOWN)));
        }
    }
    if (s_down[ROLL]) g.wButtons |= XINPUT_GAMEPAD_X;
    if (s_down[RS] && s_rx * s_rx + s_ry * s_ry > 0.2f) {               /* a move on each of eight ways, many fighters' supers on the diagonals: a narrow place, so near one is on it */
        float a = atan2f(-s_ry, s_rx), q = 0.78539816f, e = floorf(a / q + 0.5f) * q;
        if (fabsf(a - e) < 0.21f) a = e;
        g.sThumbRX = (SHORT)(32767 * cosf(a)); g.sThumbRY = (SHORT)(32767 * sinf(a));
    }
    for (i = 0; i < 8; i++) if (s_down[SP + i]) {
        g.sThumbRX = (SHORT)(WAY_X[i] * (WAY_Y[i] ? 23170 : 32767)); g.sThumbRY = (SHORT)(WAY_Y[i] * (WAY_X[i] ? 23170 : 32767)); break;
    }
    sdl3pad_set_touch(s_show, &g);
    s_changed = 1;
}

/* The control under a finger; a little beside it counts, the nearest first. */
static int at(int x, int y)
{
    int i, best = -1;
    float bd = 1.25f;
    for (i = 0; i < NN; i++) {
        float dx = ((float)(x - s_c[i].x) - (float)s_c[i].w / 2) / ((float)s_c[i].w / 2), dy = ((float)(y - s_c[i].y) - (float)s_c[i].h / 2) / ((float)s_c[i].h / 2), d = sqrtf(dx * dx + dy * dy);
        if ((!s_full && i != MENU && i != ROOM) || hidden_eo(i)) continue;
        if (s_c[i].w && d < bd && (i != ROOM || room_hidden() || (s_edit && port_ui_root()))) { bd = d; best = i; }
    }
    return best;
}
int port_menu_open(void)
{
    extern int cvs2_overlay_shown(void);
    Share *s = port_share_room();
    return cvs2_overlay_shown() || (s && s->menu);
}
static int never(void) { static int v = -1; if (v < 0) { const char *e = getenv("CVS2_TOUCH"); v = !e || !*e ? 0 : *e == '0' ? 1 : 2; } return v; }

/* ---- the editor: every finger is its own ---- */
static int in(const Ctl *c, int x, int y) { return c->w && x >= c->x && x < c->x + c->w && y >= c->y && y < c->y + c->h; }
static void size(int pct)
{
    Own *o = &s_own[s_tall][s_sel];
    if (s_sel < 0) return;
    o->pct = pct < 50 ? 50 : pct > 250 ? 250 : pct;
    settle(s_sel); s_changed = 1;
}
static void tools(void)                                 /* their pictures and places, round s_px, s_py (the middle) */
{
    static const char *const T[TOOLS] = { "Smaller", "Bigger", "Remove", "Reset", "Done", "" };
    int i, k, u = (s_ew < s_eh ? s_ew : s_eh) * 9 / 100, w = u * 26 / 10, g = u / 5, sure = s_sure && SDL_GetTicks() - s_sure < 4000, n = 0, rows, x, y, tw;
    if (w * 5 + g * 6 > s_ew) { w = (s_ew - g * 6) / 5; }
    x = s_eo && !s_tall && s_usual[RS].x > s_ew / 2 ? s_usual[RS].x - 2 * g : s_ew;      /* EO-ISM's second stick stands higher than the buttons: beside it */
    if (w * 5 + g * 6 > x) w = (x - g * 6) / 5;
    if (u > w * 42 / 100) u = w * 42 / 100;
    tw = 5 * w + 4 * g;
    if (!s_px) {
        s_px = s_ew / 2; s_py = s_eh * 2 / 5;
        if (s_px + tw / 2 > x) s_px = x - tw / 2;
        if (x != s_ew) s_py = 0;                        /* as high as it goes: below are the stick and ROLL */
    }
    if (s_px < tw / 2) s_px = tw / 2;
    if (s_px > s_ew - tw / 2) s_px = s_ew - tw / 2;
    for (i = 0; i < NN; i++) if (!hidden_eo(i) && !shown(i)) n++;
    rows = (n + 4) / 5;
    if (s_py > s_eh - (rows + 1) * (u + g)) s_py = s_eh - (rows + 1) * (u + g);
    if (s_py < 2 * u + 3 * g) s_py = 2 * u + 3 * g;
    for (i = 0; i < TOOLS; i++) {
        Ctl *c = &s_tool[i];
        int cw = i == T_HINT ? tw : i > T_HINT ? (tw - g) / 2 : w, key = s_sel + 100 * s_eo;
        if (c->w != cw || c->h != u || (i == T_HINT && s_tool_sel != key) || (i == T_RESET && s_tool_sure != sure)) {
            char t[80];
            if (i > T_HINT) snprintf(t, sizeof t, "%s", i == T_AC ? "AC-ISM controls" : "EO-ISM controls");
            else if (i != T_HINT) snprintf(t, sizeof t, "%s", i == T_RESET && sure ? "Sure?" : T[i]);
            else if (s_sel < 0) snprintf(t, sizeof t, s_eo ? "Drag to move, tap to change; add special moves below" : "Drag a control to move it, tap it to change it");
            else snprintf(t, sizeof t, "%s: drag to move, two fingers to size", s_sel == STICK ? "Stick" : s_sel == RS ? "Special moves" : s_sel >= SP ? "Special move" : name_of(s_sel));
            unpaint(c); c->w = cw; c->h = u;
            c->px[0] = paint(cw, u, t, i == T_DONE ? RGB(70, 205, 90) : i == T_REMOVE || i == T_RESET ? RGB(240, 65, 65) : i > T_HINT ? ORANGE : RGB(235, 238, 250), 0, 2);
            if (i > T_HINT) c->px[1] = paint(cw, u, t, ORANGE, 1, 2);
            c->version = ++s_ver * 2;
        }
        if (i > T_HINT) { c->x = s_px - tw / 2 + (i - T_AC) * (cw + g); c->y = s_py - 2 * (u + g); continue; }
        c->x = i == T_HINT ? s_px - tw / 2 : s_px - tw / 2 + i * (w + g); c->y = i == T_HINT ? s_py - u - g : s_py;
    }
    s_tool_sel = s_sel + 100 * s_eo; s_tool_sure = sure;
    for (i = k = 0; i < NN; i++) {                       /* what was taken away, to bring back */
        Ctl *c = &s_chip[i];
        if (hidden_eo(i) || shown(i)) { unpaint(c); c->w = 0; continue; }
        x = n - k / 5 * 5; if (x > 5) x = 5;            /* in its row; five to a row */
        x = s_px - (x * w + (x - 1) * g) / 2; y = s_py + (k / 5 + 1) * (u + g);
        if (c->w != w || c->h != u || !c->px[0]) {
            char t[24];
            snprintf(t, sizeof t, "+ %s", i == STICK ? "STICK" : i == RS ? "SPECIALS" : name_of(i));
            unpaint(c); c->w = w; c->h = u; c->px[0] = paint(w, u, t, color_of(i), 0, 2 | (i >= SP ? shape_of(i) : 0)); c->version = ++s_ver * 2;
        }
        c->x = x + k++ % 5 * (w + g); c->y = y;
    }
}
static void edit_over(void)
{
    Share *s = port_share_room();
    s_edit = 0; s_edit_want = 0; s_sel = s_drag = -1; s_sure = 0;
    memset(s_e, 0, sizeof s_e);
    if (s) { s->edit = 0; port_share_wake(s); }
    pad_out();
}
void port_touch_edit_done(void) { Share *g = port_share_game(); if (g) { g->edit = 0; port_share_wake(g); } else if (s_edit) edit_over(); }
static int edit_finger(uint64_t id, int x, int y, int what)
{
    int i, k = -1, slot = -1;
    for (i = 0; i < 2; i++) if (s_e[i].on && s_e[i].id == id) slot = i;
    s_changed = 1;
    if (what > 0) {
        for (i = 0; i < 2 && s_e[i].on; i++) {}
        if (i == 2) return 1;
        s_e[i].on = 1; s_e[i].id = id; s_e[i].x = x; s_e[i].y = y;
        if (i == 1 || s_e[1].on) {                      /* a second finger: the size */
            float dx = (float)(s_e[0].x - s_e[1].x), dy = (float)(s_e[0].y - s_e[1].y);
            s_pinch = s_sel >= 0 && s_drag != NN ? sqrtf(dx * dx + dy * dy) : 0;
            if (s_sel >= 0) s_pinch_pct = s_own[s_tall][s_sel].pct;
            if (s_pinch < 8) s_pinch = 0;
            return 1;
        }
        s_moved = 0; s_drag = -1;
        for (i = 0; i < T_HINT; i++) if (in(&s_tool[i], x, y)) {
            Uint64 sure = s_sure;
            s_sure = 0;
            if (i == T_DONE) { edit_over(); return 1; }
            if (i == T_RESET) {
                if (!sure || SDL_GetTicks() - sure > 4000) { s_sure = SDL_GetTicks(); return 1; }
                s_sel = -1;                             /* this page's */
                for (k = 0; k < NN; k++) if (!hidden_eo(k)) { own_usual(s_tall, k); own_save(k); }
                for (k = 0; k < N; k++) settle(k);
                settle_eo();
            } else if (s_sel >= 0) {
                if (i == T_REMOVE) {
                    if (s_sel == MENU || s_sel == ROOM) return 1;        /* the way back here */
                    s_own[s_tall][s_sel].on = 0; settle(s_sel); own_save(s_sel); s_sel = -1;
                } else { size(s_own[s_tall][s_sel].pct + (i == T_BIG ? 10 : -10)); own_save(s_sel); }
            }
            return 1;
        }
        s_sure = 0;
        for (i = T_AC; i <= T_EO; i++) if (in(&s_tool[i], x, y)) { s_edit_eo = s_eo = i == T_EO; s_sel = -1; s_px = 0; return 1; }
        for (i = 0; i < NN; i++) if (in(&s_chip[i], x, y)) { s_own[s_tall][i].on = 1; if (s_eo) settle_eo(); settle(i); own_save(i); s_sel = i; return 1; }
        if (in(&s_tool[T_HINT], x, y)) { s_drag = NN; return 1; }
        if ((k = at(x, y)) >= 0) s_drag = k;
        s_sel = k;
        return 1;
    }
    if (slot < 0) return 1;
    if (what == 0) {
        int dx = x - s_e[slot].x, dy = y - s_e[slot].y;
        if (s_e[0].on && s_e[1].on) {
            float ax, ay;
            s_e[slot].x = x; s_e[slot].y = y;
            ax = (float)(s_e[0].x - s_e[1].x); ay = (float)(s_e[0].y - s_e[1].y);
            if (s_pinch > 0 && s_sel >= 0) { size((int)((float)s_pinch_pct * sqrtf(ax * ax + ay * ay) / s_pinch)); s_moved = 1; }
            return 1;
        }
        if (s_drag < 0 || (!s_moved && dx * dx + dy * dy < s_eh * s_eh / 6400)) return 1;     /* a tap is not a move */
        s_e[slot].x = x; s_e[slot].y = y; s_moved = 1;
        if (s_drag == NN) { s_px += dx; s_py += dy; }
        else {
            Own *o = &s_own[s_tall][s_drag];
            Ctl *c = &s_c[s_drag];
            static float fx, fy; static int of = -1, lx, ly;     /* the finger's own way, so the edge does not eat it */
            if (of != s_drag || lx != c->x || ly != c->y) { fx = (float)c->x + (float)c->w / 2; fy = (float)c->y + (float)c->h / 2; }
            fx += (float)dx; fy += (float)dy;
            o->x = (int)lroundf((fx - (float)s_at.x) * 10000 / (float)s_at.w); o->y = (int)lroundf((fy - (float)s_at.y) * 10000 / (float)s_at.h);
            settle(s_drag); of = s_drag; lx = c->x; ly = c->y;
            o->x = (int)lroundf((float)(c->x + c->w / 2 - s_at.x) * 10000 / (float)s_at.w); o->y = (int)lroundf((float)(c->y + c->h / 2 - s_at.y) * 10000 / (float)s_at.h);
            fx = (float)c->x + (float)c->w / 2; fy = (float)c->y + (float)c->h / 2;
        }
        return 1;
    }
    s_e[slot].on = 0;
    if (s_moved && s_sel >= 0) own_save(s_sel);
    s_drag = -1; s_pinch = 0;                           /* the finger left of two moves nothing */
    if (!s_e[0].on && !s_e[1].on) s_moved = 0;
    return 1;
}
static void one(TouchPic *o, int id, const Ctl *c, int j) { memset(o, 0, sizeof *o); o->a = 1; o->id = id; o->x = c->x; o->y = c->y; o->w = c->w; o->h = c->h; o->px = c->px[j]; o->version = c->version + (uint32_t)j; }

int port_touch_finger(uint64_t id, int x, int y, int what)
{
    int i, k, slot = -1, menu = 0, seen = s_full || s_fade > 0.3f;
    if (never() == 1) return 0;
    s_touched = SDL_GetTicks();
    if (s_edit) return edit_finger(id, x, y, what);
    for (i = 0; i < 10; i++) if (s_f[i].on && s_f[i].id == id) slot = i;
    if (what > 0) {
        if (!s_show || !s_ready || !seen) return 0;             /* the first touch only brings them */
        k = at(x, y);
        if (port_menu_open() && k != MENU) return 0;       /* the F1 menu is over them */
        if (k < 0) return 0;
        for (i = 0; i < 10 && s_f[i].on; i++) {}
        if (i == 10) return 1;
        s_f[slot = i].on = 1; s_f[i].id = id; s_f[i].k = k;
        if (k == MENU) menu = 2; else if (k == ROOM) menu = 3;
    } else if (slot < 0) return 0;
    k = s_f[slot].k;
    if (what < 0) s_f[slot].on = 0;
    else if (k == STICK) { s_sx = ((float)(x - s_c[k].x) - (float)s_c[k].w / 2) / ((float)s_c[k].w / 2); s_sy = ((float)(y - s_c[k].y) - (float)s_c[k].h / 2) / ((float)s_c[k].h / 2); }
    else if (k == RS) { s_rx = ((float)(x - s_c[k].x) - (float)s_c[k].w / 2) / ((float)s_c[k].w / 2); s_ry = ((float)(y - s_c[k].y) - (float)s_c[k].h / 2) / ((float)s_c[k].h / 2); }
    else if (is_button(k) && (i = at(x, y)) >= 0 && is_button(i)) s_f[slot].k = i;       /* a finger slides from button to button */
    memset(s_down, 0, sizeof s_down);
    for (i = 0; i < 10; i++) if (s_f[i].on) s_down[s_f[i].k] = 1;
    pad_out();
    return menu ? menu : 1;
}

int port_touch_where(int k, SDL_Rect *r)                         /* tests (window.c): a control's place */
{
    if (s_edit && k >= 100) {                                   /* the editor's: 100 a tool, 110 what can be added */
        const Ctl *c = k < 100 + TOOLS ? &s_tool[k - 100] : k >= 110 && k < 110 + NN ? &s_chip[k - 110] : NULL;
        if (!c || !c->w) return 0;
        r->x = c->x; r->y = c->y; r->w = c->w; r->h = c->h; return 1;
    }
    if (k < 0 || k >= NN || !s_c[k].w || hidden_eo(k)) return 0;
    r->x = s_c[k].x; r->y = s_c[k].y; r->w = s_c[k].w; r->h = s_c[k].h; return 1;
}
int port_touch_tick(void)
{
    static int touch = -1;
    int n = 0, show, r;
    Uint64 pad = sdl3pad_last_used(&n);
    if (touch < 0) { int c = 0; SDL_TouchID *t = SDL_GetTouchDevices(&c); touch = c > 0; SDL_free(t); }
    show = never() == 1 ? 0 : never() == 2 ? 1 : s_touched > pad || (touch && !n && !pad);
    if (n && s_touched && s_touched > pad && SDL_GetTicks() - s_touched > 20000) show = 0;     /* a pad is there after all */
    { extern volatile int port_first_run_open; if (port_first_run_open) show = 0; }
    { Share *s = port_share_room(); uint32_t v = s ? s->controls : 0; if (v) s_want = (int)v - 1; }        /* set in the room's game */
    r = never() == 2 || port_touch_setting();
    {   /* the editor opens and closes */
        Share *s = port_share_room();
        if (s_edit && s_edit_room && (!s || !s->edit)) edit_over();
        if (!s_edit && (s_edit_want || (s && s->edit))) { s_edit = 1; s_edit_eo = eo_now() >> 1 & 1; s_edit_room = s != NULL; s_edit_want = 0; s_sel = s_drag = -1; s_px = 0; memset(s_e, 0, sizeof s_e); memset(s_f, 0, sizeof s_f); memset(s_down, 0, sizeof s_down); pad_out(); }
        if (s_edit) { show = r = 1; if (s_sure && SDL_GetTicks() - s_sure > 4000) { s_sure = 0; s_changed = 1; } }
    }
    {   /* a fight with EO-ISM begins or ends: the fingers on controls that go are let go, the stick's stays */
        static int was; int e = eo_now(), i;
        if (s_edit) e = s_edit_eo << 1;                 /* the page that is open */
        if (e != was) {
            was = e; s_eo = e >> 1 & 1; s_changed = 1;
            if (getenv("CVS2_FINGERS")) fprintf(stderr, "[TOUCH] %u ms: %s\n", (unsigned)SDL_GetTicks(), s_eo ? "EO-ISM" : "all buttons");
            memset(s_down, 0, sizeof s_down);
            for (i = 0; i < 10; i++) if (s_f[i].on) { if (hidden_eo(s_f[i].k)) s_f[i].on = 0; else s_down[s_f[i].k] = 1; }
            pad_out();
        }
    }
    if (r != s_full) { s_full = r; s_changed = 1; memset(s_f, 0, sizeof s_f); memset(s_down, 0, sizeof s_down); pad_out(); }
    {   /* MENU alone: there for a while after a touch, then it fades */
        Uint64 t = SDL_GetTicks() - s_touched;
        float a = s_full ? 1.0f : !s_show || !s_touched ? 0.0f : t < 2500 ? 1.0f : t < 3200 ? 1.0f - (float)(t - 2500) / 700.0f : 0.0f;
        int i;
        if (s_show) for (i = 0; i < 10; i++) if (s_f[i].on) a = 1.0f;
        static int after;                               /* drawn twice more once it is gone, should the last picture have been lost */
        i = s_full || t < 3500 ? 0 : t < 4500 ? 1 : 2;
        if (i != after) { if (i) s_changed = 1; after = i; }
        if (a != s_fade) { s_fade = a; s_changed = 1; }
    }
    if (show != s_show) { s_show = show; if (!show) { memset(s_f, 0, sizeof s_f); memset(s_down, 0, sizeof s_down); } pad_out(); }
    r = s_changed; s_changed = 0;
    return r;
}

int port_touch_pics(TouchPic *o, int x, int y, int w, int h, int strip, int W, int H)
{
    int i, n = 0;
    if (!s_show || w < 64 || h < 64) return 0;
    if (!s_full && s_fade <= 0) return 0;
    if (x != s_ax || y != s_ay || w != s_aw || h != s_ah || s_room != room_hidden() || s_lay_full != s_full || s_ew != W || s_eh != H) { s_ew = W; s_eh = H; s_px = 0; layout(x, y, w, h, strip, W, H); }
    if (s_edit) {
        static const uint32_t dim = 0x73000000u;
        static Ctl d;
        if (s_eo) settle_eo();
        d.px[0] = (uint32_t *)(uintptr_t)&dim; d.w = d.h = 1;
        one(&o[n], ID_DIM, &d, 0); o[n].dw = W; o[n++].dh = H;
        for (i = 0; i < NN; i++) {
            if (!s_c[i].w || hidden_eo(i) || (i == ROOM && !port_ui_root())) continue;
            one(&o[n++], i, &s_c[i], i == s_sel);
        }
        if (s_drag < 0 || s_drag == NN || !s_moved) {    /* the tools, out of the way while a control moves */
            tools();
            for (i = 0; i < TOOLS; i++) { if ((i == T_REMOVE && (s_sel < 0 || s_sel == MENU || s_sel == ROOM)) || (i < T_REMOVE && s_sel < 0)) { one(&o[n], ID_TOOL + i, &s_tool[i], 0); o[n++].a = 0.35f; continue; } one(&o[n++], ID_TOOL + i, &s_tool[i], i == (s_eo ? T_EO : T_AC)); }
            for (i = 0; i < NN; i++) if (s_chip[i].w) one(&o[n++], ID_CHIP + i, &s_chip[i], 0);
        }
        return n;
    }
    if (s_eo) settle_eo();                              /* the player may have moved what it follows */
    for (i = 0; i < NN; i++) {
        Ctl *c = &s_c[i];
        int on = i != STICK && i != RS && s_down[i], id = i < N ? i : i + 100;
        if ((!s_full && i != MENU && i != ROOM) || hidden_eo(i)) continue;
        if ((port_menu_open() && i != MENU) || (i == ROOM && !room_hidden()) || !c->px[on]) continue;
        o[n].dw = o[n].dh = 0; o[n].a = s_fade; o[n].id = id; o[n].x = c->x; o[n].y = c->y; o[n].w = c->w; o[n].h = c->h; o[n].px = c->px[on]; o[n++].version = c->version + (uint32_t)on;
        if (i == STICK && s_knob.px[0]) {
            float l = sqrtf(s_sx * s_sx + s_sy * s_sy), f = s_down[STICK] ? (l > 0.62f ? 0.62f / l : 1) : 0;
            s_kx = c->x + c->w / 2 + (int)(s_sx * f * (float)c->w / 2) - s_knob.w / 2; s_ky = c->y + c->h / 2 + (int)(s_sy * f * (float)c->h / 2) - s_knob.h / 2;
            o[n].dw = o[n].dh = 0; o[n].a = s_fade; o[n].id = N; o[n].x = s_kx; o[n].y = s_ky; o[n].w = o[n].h = s_knob.w; o[n].px = s_knob.px[0]; o[n++].version = s_knob.version;
        }
        if (i == RS && s_knob2.px[0]) {
            float l = sqrtf(s_rx * s_rx + s_ry * s_ry), f = s_down[RS] ? (l > 0.62f ? 0.62f / l : 1) : 0;
            memset(&o[n], 0, sizeof o[n]); o[n].a = s_fade; o[n].id = 130; o[n].w = o[n].h = s_knob2.w; o[n].px = s_knob2.px[0];
            o[n].x = c->x + c->w / 2 + (int)(s_rx * f * (float)c->w / 2) - s_knob2.w / 2; o[n].y = c->y + c->h / 2 + (int)(s_ry * f * (float)c->h / 2) - s_knob2.h / 2; o[n++].version = s_knob2.version;
        }
    }
    return n;
}
