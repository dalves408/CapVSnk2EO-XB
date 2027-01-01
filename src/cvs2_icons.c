/* cvs2_icons.c - the button icons in the game's own screens (Controller Settings, the lists of moves and wherever else it shows
 * a button), for the device in use.
 *
 * The game has them in one sheet of its program (256x256), 32 pixels each: B A BACK Y X Black White EO, and below B A Y START: the
 * first Xbox's pad. A draw that takes only those gets them from a sheet drawn here instead, balls in the game's own manner: an Xbox
 * pad's with the bumpers and triggers of today, a PlayStation pad's shapes, a Nintendo or Retro pad's letters, or the caps of the
 * keys that are set for them. The game's Black is LB and LT together and its White RB and RT, so those icons name both.
 *
 * Both renderers ask for each draw (gpu_backend.c, port/src/render_gpu.c), on their one drawing thread. CVS2_ICONS=0: off. */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cvs2_ui.h"
#include "cvs2_icons.h"
#include "cvs2_settings.h"

extern const char *cvs2_key_name(int vk);          /* cvs2_overlay.c */

enum { I_B, I_A, I_BACK, I_Y, I_X, I_LEFT, I_RIGHT, I_START, I_N, I_LT = I_N, I_RT, I_ALL };      /* the last two: a trigger alone, for the fight's own page */
/* What each 32x32 place of the sheet's first two rows holds; -1: not a button */
static const signed char PLACE[16] = { I_B, I_A, I_BACK, I_Y, I_X, I_LEFT, I_RIGHT, -1, I_B, I_A, I_Y, I_START, -1, -1, -1, -1 };

#define BIG (ICONS_CELL * 2)        /* drawn at twice the size, then halved */
#define U (BIG / 32.0f)             /* a pixel of the game's own */
typedef struct { float r, g, b, a; } Px;          /* colour times alpha */
static Px s_px[BIG * BIG];

static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static void over(Px *p, float r, float g, float b, float a)
{
    p->r = r * a + p->r * (1 - a); p->g = g * a + p->g * (1 - a); p->b = b * a + p->b * (1 - a); p->a = a + p->a * (1 - a);
}
#define CH(c, s) ((float)((c) >> (s) & 255u) / 255.0f)
#define EACH(x, y) for (y = 0; y < BIG; y++) for (x = 0; x < BIG; x++)

/* A ball: the light from the upper left, the far side in shadow, a thin dark edge. In units of the game's pixels. */
static void ball(float cx, float cy, float rad, uint32_t rgb, float shine)
{
    int x, y;
    EACH(x, y) {
        float dx = (x + 0.5f) / U - cx, dy = (y + 0.5f) / U - cy, d = sqrtf(dx * dx + dy * dy), in = clampf((rad - d) * U + 0.5f, 0, 1);
        float nx, ny, nz, lit, hl, rim, k[3], c; int i;
        if (in <= 0) continue;
        nx = dx / rad; ny = dy / rad; nz = sqrtf(clampf(1 - nx * nx - ny * ny, 0, 1));
        lit = clampf(nx * -0.50f + ny * -0.45f + nz * 0.74f, 0, 1);
        hl = powf(clampf(nx * -0.36f + ny * -0.40f + nz * 0.84f, 0, 1), 22.0f) * shine;
        rim = clampf((d - (rad - 1.3f)) * 1.2f, 0, 1);
        for (i = 0; i < 3; i++) {
            c = CH(rgb, 16 - 8 * i);
            c = c * (0.30f + 0.95f * lit) + 0.10f * lit;
            c = clampf(c + (1 - c) * hl, 0, 1);
            k[i] = c * (1 - 0.72f * rim);
        }
        over(&s_px[y * BIG + x], k[0], k[1], k[2], in);
    }
}

static float box_d(float px, float py, float cx, float cy, float hw, float hh, float r)
{
    float qx = fabsf(px - cx) - hw + r, qy = fabsf(py - cy) - hh + r, mx = qx > 0 ? qx : 0, my = qy > 0 ? qy : 0;
    return sqrtf(mx * mx + my * my) + ((qx > qy ? qx : qy) < 0 ? (qx > qy ? qx : qy) : 0) - r;
}

/* A rounded box from one colour down to another, with an edge. */
static void box(float cx, float cy, float hw, float hh, float r, uint32_t top, uint32_t bot, uint32_t edge, float ew)
{
    int x, y;
    EACH(x, y) {
        float px = (x + 0.5f) / U, py = (y + 0.5f) / U, d = box_d(px, py, cx, cy, hw, hh, r), in = clampf(-d * U + 0.5f, 0, 1), e, t;
        if (in <= 0) continue;
        t = clampf((py - cy + hh) / (2 * hh), 0, 1); e = clampf((d + ew) * U + 0.5f, 0, 1);
        over(&s_px[y * BIG + x], (CH(top, 16) * (1 - t) + CH(bot, 16) * t) * (1 - e) + CH(edge, 16) * e,
             (CH(top, 8) * (1 - t) + CH(bot, 8) * t) * (1 - e) + CH(edge, 8) * e, (CH(top, 0) * (1 - t) + CH(bot, 0) * t) * (1 - e) + CH(edge, 0) * e, in);
    }
}

/* Lines: a PlayStation pad's shapes, and the marks on START and BACK. */
static float seg_d(float px, float py, float ax, float ay, float bx, float by)
{
    float vx = bx - ax, vy = by - ay, t = clampf(((px - ax) * vx + (py - ay) * vy) / (vx * vx + vy * vy), 0, 1);
    return hypotf(px - ax - vx * t, py - ay - vy * t);
}
static void mark(const float (*s)[4], int n, float w, uint32_t rgb)
{
    int x, y, i;
    EACH(x, y) {
        float d = 1e9f, a;
        for (i = 0; i < n; i++) d = fminf(d, seg_d((x + 0.5f) / U, (y + 0.5f) / U, s[i][0], s[i][1], s[i][2], s[i][3]));
        if ((a = clampf((w / 2 - d) * U + 0.5f, 0, 1)) > 0) over(&s_px[y * BIG + x], CH(rgb, 16), CH(rgb, 8), CH(rgb, 0), a);
    }
}
static void ring(float cx, float cy, float rad, float w, uint32_t rgb)
{
    int x, y;
    EACH(x, y) {
        float d = fabsf(hypotf((x + 0.5f) / U - cx, (y + 0.5f) / U - cy) - rad), a = clampf((w / 2 - d) * U + 0.5f, 0, 1);
        if (a > 0) over(&s_px[y * BIG + x], CH(rgb, 16), CH(rgb, 8), CH(rgb, 0), a);
    }
}

/* A word in the menu's letters, as large as fits in w by h pixels of the game's; edge: a dark outline this wide. */
static void word(const char *s, float cx, float cy, float w, float h, uint32_t rgb, float edge)
{
    static uint8_t cov[BIG * BIG];
    BITMAPINFO bi;
    void *bits = NULL;
    HDC sdc = GetDC(NULL), dc = CreateCompatibleDC(sdc);
    HBITMAP bm;
    HGDIOBJ ob;
    UiFonts f;
    float k = h * U / 15.0f;
    int x, y, er = (int)(edge * U + 0.5f), x0 = BIG, x1 = -1, y0 = BIG, y1 = -1, mx, my;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = BIG; bi.bmiHeader.biHeight = -BIG;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (bm && bits) {
        RECT r;
        ob = SelectObject(dc, bm);
        memset(bits, 0, (size_t)BIG * BIG * 4);
        for (;;) {                                  /* the word as large as fits: "SELECT" is much smaller than "A" */
            SIZE sz; HGDIOBJ o2;
            ui_fonts_make(&f, k);
            o2 = SelectObject(dc, f.key); GetTextExtentPoint32A(dc, s, (int)strlen(s), &sz); SelectObject(dc, o2);
            if ((float)sz.cx <= w * U || k < 0.6f) break;
            ui_fonts_free(&f); k *= 0.94f;
        }
        SetBkMode(dc, TRANSPARENT);
        SetRect(&r, 0, 0, BIG, BIG);
        ui_text(dc, f.key, RGB(255, 255, 255), &r, s, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
        GdiFlush();
        EACH(x, y) {
            uint8_t c = (uint8_t)(((uint32_t *)bits)[y * BIG + x] >> 8);
            cov[y * BIG + x] = c;
            if (c > 60) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
        }
        ui_fonts_free(&f);
        if (x1 >= x0) {                             /* in the middle by what is seen, not by the line's height */
            int pass;
            mx = (int)(cx * U) - (x0 + x1 + 1) / 2; my = (int)(cy * U) - (y0 + y1 + 1) / 2;
            for (pass = er ? 0 : 1; pass < 2; pass++) EACH(x, y) {
                int sx = x - mx, sy = y - my, c = 0, i, j;
                if (pass) { if (sx >= 0 && sy >= 0 && sx < BIG && sy < BIG) c = cov[sy * BIG + sx]; }
                else for (j = -er; j <= er; j++) for (i = -er; i <= er; i++)
                    if (i * i + j * j <= er * er + 1 && sx + i >= 0 && sy + j >= 0 && sx + i < BIG && sy + j < BIG && cov[(sy + j) * BIG + sx + i] > c) c = cov[(sy + j) * BIG + sx + i];
                if (c) over(&s_px[y * BIG + x], pass ? CH(rgb, 16) : 0.04f, pass ? CH(rgb, 8) : 0.03f, pass ? CH(rgb, 0) : 0.03f, (float)c / 255.0f);
            }
        }
        SelectObject(dc, ob);
    }
    if (bm) DeleteObject(bm);
    DeleteDC(dc); ReleaseDC(NULL, sdc);
}

static void key_cap(const char *s, float cy, float hh)
{
    box(16, cy, 13, hh, 3.2f, 0x6E5F4E, 0x3A2F26, 0x120D0A, 0.9f);                           /* its side */
    box(16, cy - 0.9f, 11.2f, hh - 1.9f, 2.4f, 0xFFF8E8, 0xD8C6A4, 0xFFFFFF, 0.5f);          /* its top */
    word(s, 16, cy - 0.9f, 20.5f, hh * 1.25f < 15 ? hh * 1.25f : 15, 0x24170E, 0);
}

/* A key's name, short enough for a cap */
static void key_word(int row, char *out, size_t n)
{
    static const char *const L[][2] = { { "Up arrow", "Up" }, { "Down arrow", "Down" }, { "Left arrow", "Left" }, { "Right arrow", "Right" },
        { "Backspace", "Bksp" }, { "Page Up", "PgUp" }, { "Page Down", "PgDn" }, { "Caps Lock", "Caps" }, { "Insert", "Ins" }, { "Delete", "Del" },
        { "Left Shift", "Shift" }, { "Right Shift", "Shift" }, { "Left Ctrl", "Ctrl" }, { "Right Ctrl", "Ctrl" }, { "Num Enter", "Enter" } };
    const char *s;
    size_t i;
    int vk = cvs2_key(row);
    s = vk ? cvs2_key_name(vk) : "-";
    for (i = 0; i < sizeof L / sizeof *L; i++) if (!_stricmp(s, L[i][0])) s = L[i][1];
    snprintf(out, n, "%s", s);
}

static void draw_icon(int what, int style)
{
    static const signed char FACE[I_ALL] = { 1, 0, -1, 3, 2, -1, -1, -1, -1, -1 };      /* by place: 0 bottom, 1 right, 2 left, 3 top */
    static const uint8_t ROW[I_ALL] = { 9, 8, 5, 11, 10, 13, 12, 4, 14, 15 };           /* the toolkit's key map */
    char a[40], b[40];
    int k = FACE[what];
    memset(s_px, 0, sizeof s_px);
    if (style == PR_KEYS) {
        key_word(ROW[what], a, sizeof a);
        if (what != I_LEFT && what != I_RIGHT) { key_cap(a, 16, 11.5f); return; }
        key_word(what == I_LEFT ? 14 : 15, b, sizeof b);
        key_cap(a, 9, 6.6f); key_cap(b, 22.6f, 6.6f);
        return;
    }
    if (k >= 0) {
        int ps = style == PR_PS4 || style == PR_PS5;
        static const uint32_t XB[4] = { 0x1FA82C, 0xE0181E, 0x1478F0, 0xFFC42A }, PS[4] = { 0x86B4FF, 0xFF6B6B, 0xF58CE0, 0x46E0B4 };
        static const char XL[4][2] = { "A", "B", "X", "Y" }, NL[4][2] = { "B", "A", "Y", "X" };
        if ((ui_face_swap & 1) && k < 2) k ^= 1;
        if ((ui_face_swap & 2) && k >= 2) k = 5 - k;
        if (ps) {
            static const float X[2][4] = { { 11.6f, 11.6f, 20.4f, 20.4f }, { 11.6f, 20.4f, 20.4f, 11.6f } };
            static const float S[4][4] = { { 11.4f, 11.4f, 20.6f, 11.4f }, { 20.6f, 11.4f, 20.6f, 20.6f }, { 20.6f, 20.6f, 11.4f, 20.6f }, { 11.4f, 20.6f, 11.4f, 11.4f } };
            static const float T[3][4] = { { 16, 9.8f, 21.8f, 19.6f }, { 21.8f, 19.6f, 10.2f, 19.6f }, { 10.2f, 19.6f, 16, 9.8f } };
            ball(16, 16, 13, 0x3C3E48, 0.55f);
            if (k == 0) mark(X, 2, 2.3f, PS[0]); else if (k == 1) ring(16, 16, 5.6f, 2.3f, PS[1]);
            else if (k == 2) mark(S, 4, 2.2f, PS[2]); else mark(T, 3, 2.2f, PS[3]);
        } else if (style == PR_NINTENDO) { ball(16, 16, 13, 0x3A3A40, 0.55f); word(NL[k], 16, 16, 22, 17, 0xFFFFFF, 0); }
        else if (style == PR_RETRO) { ball(16, 16, 13, 0xE6DCC8, 0.7f); word(XL[k], 16, 16, 22, 17, 0x1C1410, 0); }
        else { ball(16, 16, 13, XB[k], 0.9f); word(XL[k], 16, 16, 22, 17, 0x140C0A, 0); }
        return;
    }
    if (what >= I_LT) {
        box(16, 16, 14, 8.6f, 5.6f, 0x5C5A62, 0x17151B, 0xF2EEE6, 1.0f);
        word(ui_prompt_word(what == I_RT ? "RT" : "LT", style), 16, 16, 23, 13, 0xFFFFFF, 0);
        return;
    }
    if (what == I_LEFT || what == I_RIGHT) {                /* the bumper over the trigger */
        int r = what == I_RIGHT;
        box(16, 9.2f, 13, 6.1f, 4.4f, 0x5C5A62, 0x17151B, 0xF2EEE6, 0.9f);
        box(16, 22.8f, 13, 6.1f, 4.4f, 0x5C5A62, 0x17151B, 0xF2EEE6, 0.9f);
        word(ui_prompt_word(r ? "RB" : "LB", style), 16, 9.2f, 21, 9.5f, 0xFFFFFF, 0);
        word(ui_prompt_word(r ? "RT" : "LT", style), 16, 22.8f, 21, 9.5f, 0xFFFFFF, 0);
        return;
    }
    {   /* BACK and START: the name over the button, as the game has it */
        const char *w = ui_prompt_word(what == I_START ? "START" : "BACK", style);
        static const float MENU[3][4] = { { 13, 18.6f, 19, 18.6f }, { 13, 21, 19, 21 }, { 13, 23.4f, 19, 23.4f } };
        static const float PLUS[2][4] = { { 11.5f, 16, 20.5f, 16 }, { 16, 11.5f, 16, 20.5f } };
        if (style == PR_NINTENDO) { ball(16, 16, 11, 0x3A3A40, 0.45f); mark(PLUS, what == I_START ? 2 : 1, 2.8f, 0xFFFFFF); return; }
        box(16, 21, 7.6f, 5.6f, 5.4f, 0x56545C, 0x131117, 0xF2EEE6, 0.8f);
        if (what == I_START || style == PR_PS4 || style == PR_PS5) mark(MENU, 3, 1.2f, 0xFFFFFF);
        else { static const float VIEW[1][4] = { { 13, 21, 19, 21 } }; mark(VIEW, 1, 1.8f, 0xFFFFFF); }
        word(w, 16, 8.2f, 29, 9.5f, 0xFFFFFF, 0.8f);
    }
}

/* The icon just drawn into place p of the sheet, halved, colour and alpha apart */
static void put_cell(uint32_t *sheet, int p)
{
    uint32_t *out = sheet + (p >> 3) * ICONS_CELL * ICONS_W + (p & 7) * ICONS_CELL;
    int x, y;
    for (y = 0; y < ICONS_CELL; y++) for (x = 0; x < ICONS_CELL; x++) {
        const Px *q = &s_px[y * 2 * BIG + x * 2];
        float a = (q[0].a + q[1].a + q[BIG].a + q[BIG + 1].a), r = q[0].r + q[1].r + q[BIG].r + q[BIG + 1].r, g = q[0].g + q[1].g + q[BIG].g + q[BIG + 1].g, b = q[0].b + q[1].b + q[BIG].b + q[BIG + 1].b;
        if (a < 0.02f) { out[y * ICONS_W + x] = 0x000C0A0Au; continue; }
        out[y * ICONS_W + x] = (uint32_t)(a / 4 * 255 + 0.5f) << 24 | (uint32_t)(clampf(r / a, 0, 1) * 255 + 0.5f) << 16 | (uint32_t)(clampf(g / a, 0, 1) * 255 + 0.5f) << 8 | (uint32_t)(clampf(b / a, 0, 1) * 255 + 0.5f);
    }
}

/* Where a swizzled 256x256 sheet keeps a pixel */
static uint32_t texel(uint32_t x, uint32_t y)
{
    uint32_t at = 0, k;
    for (k = 0; k < 8; k++) at |= (x >> k & 1u) << (2 * k) | (y >> k & 1u) << (2 * k + 1);
    return at;
}

static int s_log = -1;
static int is_sheet(const Nv2aTexture *t, const uint8_t *mem)     /* by its bytes: format 06 (colours as they are) has no palette */
{
    const uint32_t *px = (const uint32_t *)(mem + t->offset);
    uint32_t h = 2166136261u, x, y;
    for (y = 0; y < 64; y += 3) for (x = 0; x < 256; x += 5) h = (h ^ (px[texel(x, y)] >> 24 > 127u ? 1u : 0u)) * 16777619u;
    if (s_log) { static uint32_t said[8]; static int n; int i; for (i = 0; i < n && said[i] != h; i++) {} if (i == n && n < 8) { said[n++] = h; fprintf(stderr, "[ICONS] sheet %08X\n", h); } }
    return h == ICONS_SHEET_HASH;
}

static int sheet_here(const Nv2aTexture *t, const uint8_t *mem, unsigned frame)     /* looked at once in each picture */
{
    static struct { uint32_t at; unsigned frame; int is; } c[4];
    static unsigned n;
    unsigned i;
    for (i = 0; i < 4; i++) if (c[i].at == t->offset && c[i].frame == frame + 1u) return c[i].is;
    i = n++ & 3u;
    c[i].at = t->offset; c[i].frame = frame + 1u;
    return c[i].is = is_sheet(t, mem);
}

static unsigned keys_sum(void)
{
    static const uint8_t R[] = { 4, 5, 8, 9, 10, 11, 12, 13, 14, 15 };
    unsigned h = 0, i;
    for (i = 0; i < sizeof R; i++) h = h * 257u + (unsigned)cvs2_key(R[i]);
    return h;
}

/* ---- the Controller Settings page of a fight's pause menu ----
 * It has words in the game's font instead: X Y WHITE A B BLACK BACK for AC-ISM, and Y B R X A L BACK for EO-ISM, each letter its own
 * draw of six corners from the font's sheet, the page's title first. The word's first letter becomes the icon, the rest go. */
static struct { int on; float x0, y0, x, y, size, u, v; } s_at;          /* the draw in hand: its letter's corner, the icon's place, and its cell in the sheet */
static int page_icon(const Nv2aBatch *b, const uint8_t *mem, unsigned frame)          /* 0 not one, 1 an icon, 2 a letter that goes */
{
    static const char TITLE[] = "CONTROLLER";
    static unsigned at; static int seen;
    const Nv2aVertex *v = b->vertices;
    float x0 = fminf(v[0].x, fminf(v[1].x, v[2].x)), y0 = fminf(v[0].y, fminf(v[1].y, v[2].y)), u0 = fminf(v[0].u, fminf(v[1].u, v[2].u)), v0 = fminf(v[0].v, fminf(v[1].v, v[2].v));
    int c = (int)(u0 / 16) + ((int)(v0 / 16) - 9) * 16 + 0x40, row, side, eo, w, what, n, first;
    const char *s;
    uint32_t p;
    if (at != frame) { at = frame; seen = 0; }
    if (fabsf(y0 - 92) < 1.5f && seen < 10) { seen = c == TITLE[seen] && fabsf(x0 - (187 + 14 * seen)) < 1.5f ? seen + 1 : 0; return 0; }
    if (seen < 10 || y0 < 139 || y0 > 261) return 0;
    row = (int)((y0 - 140) / 20 + 0.5f);
    if (row < 0 || row > 6 || fabsf(y0 - (140 + 20 * row)) > 1.5f) return 0;
    side = x0 > 320; x0 -= 296 * side;
    if (x0 < 50 || x0 > 150) return 0;
    eo = mem[0x5DD9BF + 0x5B4 * side] != 0;
    w = (int8_t)mem[0x31EE14 + row + (mem[0x5EE7D2 + 4 * side] == 1 ? 10 : 0)];
    if (w < 0 || w > 6) return 0;
    memcpy(&p, mem + (eo ? 0x31EE54 : 0x31EE28) + 4 * w, 4);
    if (p < 0x10000 || p > 0x400000) return 0;
    s = (const char *)mem + p;
    n = (int)strnlen(s, 8);
    what = !strcmp(s, "X") ? I_X : !strcmp(s, "Y") ? I_Y : !strcmp(s, "A") ? I_A : !strcmp(s, "B") ? I_B : !strcmp(s, "WHITE") ? I_RIGHT : !strcmp(s, "BLACK") ? I_LEFT : !strcmp(s, "R") ? I_RT : !strcmp(s, "L") ? I_LT : !strcmp(s, "BACK") ? I_BACK : -1;
    if (what < 0) return 0;
    first = fabsf(x0 - (102 - 7 * n)) < 1.5f;
    if (!first) return 2;
    s_at.x0 = x0 + 296 * side; s_at.y0 = y0; s_at.size = what == I_BACK ? 30.0f : 22.0f; s_at.x = 103.0f + 296 * side - s_at.size / 2; s_at.y = y0 + 8 - s_at.size / 2;
    for (n = 0; n < 16 && PLACE[n] != what; n++) {}
    if (what >= I_LT) n = what == I_LT ? 12 : 7;                           /* their own places: not buttons in the game's sheet */
    s_at.u = (float)(n & 7) * 32; s_at.v = (float)(n >> 3) * 32;
    return 1;
}

void cvs2_icons_vertex(Nv2aVertex *q, float du, float dv, float k)
{
    if (s_at.on == 2) { q->x = q->y = 0; return; }
    if (s_at.on) {
        float fx = (q->x - s_at.x0) / 16, fy = (q->y - s_at.y0) / 16;
        q->x = s_at.x + fx * s_at.size; q->y = s_at.y + fy * s_at.size; q->u = s_at.u + fx * 32; q->v = s_at.v + fy * 32; q->diffuse = 0xFFFFFFFFu;
        return;
    }
    q->u = (q->u - du) * k; q->v = (q->v - dv) * k;
}

const uint32_t *cvs2_icons_for(const Nv2aBatch *b, const uint8_t *mem, unsigned frame, unsigned *serial, float *du, float *dv, float *scale)
{
    static uint32_t sheet[ICONS_W * ICONS_H];
    static unsigned s_serial, s_keys;
    static int have = -1, off = -1;
    const Nv2aTexture *t = b->texture;
    uint32_t i;
    int style, key, p, in = 0, out = 0;
    s_at.on = 0;
    if (!t || t->width != 256 || t->height != 256 || b->count < 3 || (t->color != 0x06 && (t->color != 0x0B || b->count != 6))) return NULL;
    if (off < 0) { const char *e = getenv("CVS2_ICONS"); off = e && *e == '0'; s_log = getenv("CVS2_ICONS_LOG") != NULL; }
    if (off) return NULL;
    if (t->color == 0x0B) { if (!(s_at.on = page_icon(b, mem, frame))) return NULL; }
    else for (i = 0; i + 2 < b->count; i += 3) {
        const Nv2aVertex *v = &b->vertices[i];
        float x0 = fminf(v[0].u, fminf(v[1].u, v[2].u)), x1 = fmaxf(v[0].u, fmaxf(v[1].u, v[2].u));
        float y0 = fminf(v[0].v, fminf(v[1].v, v[2].v)), y1 = fmaxf(v[0].v, fmaxf(v[1].v, v[2].v));
        int cx = (int)((x0 + x1) / 64.0f), cy = (int)((y0 + y1) / 64.0f);
        if (x0 >= -1 && y0 >= -1 && cx < 8 && cy < 2 && x1 - x0 <= 34 && y1 - y0 <= 34 && PLACE[cy * 8 + cx] >= 0) in++; else out++;
    }
    if (s_log && in) { static int n; if (n++ < 40) fprintf(stderr, "[ICONS] draw of %u: %d icons, %d others, at %.0f,%.0f uv %.1f,%.1f\n", b->count, in, out, b->vertices[0].x, b->vertices[0].y, b->vertices[0].u, b->vertices[0].v); }
    if (!s_at.on && (!in || out || !sheet_here(t, mem, frame))) return NULL;
    style = cvs2_prompt_icon_style();
    key = style * 8 + (ui_pad_model ? 4 : 0) + (ui_face_swap & 3);
    if (have != key || (style == PR_KEYS && (frame & 31u) == 0 && s_keys != keys_sum())) {
        int done[I_N], j;
        for (j = 0; j < I_N; j++) done[j] = -1;
        for (p = 0; p < 16; p++) {
            int y;
            if (PLACE[p] < 0) continue;
            if (done[(int)PLACE[p]] < 0) { draw_icon(PLACE[p], style); put_cell(sheet, p); done[(int)PLACE[p]] = p; continue; }
            j = done[(int)PLACE[p]];
            for (y = 0; y < ICONS_CELL; y++)
                memcpy(sheet + ((p >> 3) * ICONS_CELL + y) * ICONS_W + (p & 7) * ICONS_CELL, sheet + ((j >> 3) * ICONS_CELL + y) * ICONS_W + (j & 7) * ICONS_CELL, ICONS_CELL * 4);
        }
        draw_icon(I_RT, style); put_cell(sheet, 7);
        draw_icon(I_LT, style); put_cell(sheet, 12);
        have = key; s_keys = keys_sum(); s_serial++;
    }
    *du = *dv = 0.0f; *scale = 1.0f; *serial = s_serial;
    return sheet;
}
