/* cvs2_ui.c - see cvs2_ui.h. The look of this port's own menus: scorched stone, a sweep of flame, slanted metal plates, a gauge
 * for the volumes and a ring of light. All of it is made here, from noise and shapes; nothing is taken from the game.
 *
 * Shapes and titles are written straight into the 32-bit picture the caller draws on (surf), smooth at their edges; plain text and
 * the pads' buttons are GDI. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cvs2_ui.h"

/* All text is UTF-8 (names and chat come from anywhere); what is not is taken as this PC's own code page. */
#ifndef _WIN32                                      /* the port's GDI takes UTF-8 as it is (port/src/gdi.c) */
BOOL ui_extent(HDC dc, const char *s, int n, SIZE *sz) { return GetTextExtentPoint32A(dc, s, n < 0 ? (int)strlen(s) : n, sz); }
BOOL ui_textout(HDC dc, int x, int y, const char *s, int n) { return TextOutA(dc, x, y, s, n < 0 ? (int)strlen(s) : n); }
int  ui_drawtext(HDC dc, const char *s, int n, RECT *r, UINT fmt) { return DrawTextA(dc, s, n, r, fmt); }
#else
static int wide_of(const char *s, int n, wchar_t *w, int max)
{
    int k;
    if (n < 0) n = (int)strlen(s);
    if (n > max / 2) n = max / 2;
    if (!n) return 0;
    k = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, n, w, max);
    return k ? k : MultiByteToWideChar(CP_ACP, 0, s, n, w, max);
}
BOOL ui_extent(HDC dc, const char *s, int n, SIZE *sz) { wchar_t w[1200]; sz->cx = sz->cy = 0; return GetTextExtentPoint32W(dc, w, wide_of(s, n, w, 1200), sz); }
BOOL ui_textout(HDC dc, int x, int y, const char *s, int n) { wchar_t w[1200]; return TextOutW(dc, x, y, w, wide_of(s, n, w, 1200)); }
int  ui_drawtext(HDC dc, const char *s, int n, RECT *r, UINT fmt) { wchar_t w[1200]; n = wide_of(s, n, w, 1190); w[n] = 0; return DrawTextW(dc, w, n, r, fmt); }
#endif
HBITMAP ui_dib(HDC dc, int w, int h)
{
    BITMAPINFO bi; void *bits;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = max(w, 1); bi.bmiHeader.biHeight = -max(h, 1); bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    return CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
}
int ui_px(const UiFonts *f, int v) { return (int)(v * f->s + 0.5f); }

static int CALLBACK has_face_cb(const LOGFONTA *lf, const TEXTMETRICA *tm, DWORD type, LPARAM l)
{
    (void)lf; (void)tm; (void)type;
    *(int *)l = 1;
    return 0;
}

static int has_face(const char *name)
{
    LOGFONTA lf;
    HDC dc = GetDC(NULL);
    int found = 0;
    memset(&lf, 0, sizeof lf);
    lf.lfCharSet = DEFAULT_CHARSET;
    snprintf(lf.lfFaceName, sizeof lf.lfFaceName, "%s", name);
    EnumFontFamiliesExA(dc, &lf, has_face_cb, (LPARAM)&found, 0);
    ReleaseDC(NULL, dc);
    return found;
}

static const char *body_face(void)
{
    static const char *pick;
    if (!pick) pick = has_face("Bahnschrift") ? "Bahnschrift" : "Segoe UI";
    return pick;
}
static const char *title_face(void)
{
    static const char *pick;
    if (!pick) pick = has_face("Bahnschrift SemiBold Condensed") ? "Bahnschrift SemiBold Condensed" : has_face("Arial Narrow") ? "Arial Narrow" : body_face();
    return pick;
}

static HFONT mkfont(const char *face, int px, int weight, int italic)
{
    return CreateFontA(-px, 0, 0, 0, weight, (DWORD)italic, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, 0,
                       ANTIALIASED_QUALITY, 0, face);
}

void ui_fonts_make(UiFonts *f, float scale)
{
    if (scale < 0.3f) scale = 0.3f;
    f->s = scale;
    f->title = mkfont(title_face(), ui_px(f, 58), FW_BOLD, 1);
    f->art = mkfont(title_face(), ui_px(f, 30), FW_BOLD, 1);
    f->strip = mkfont(body_face(), ui_px(f, 13), FW_SEMIBOLD, 0);
    f->head = mkfont(title_face(), ui_px(f, 20), FW_BOLD, 1);
    f->body = mkfont(body_face(), ui_px(f, 16), FW_NORMAL, 0);
    f->fine = mkfont(body_face(), ui_px(f, 14), FW_NORMAL, 0);
    f->key = mkfont(body_face(), ui_px(f, 15), FW_SEMIBOLD, 0);
}

void ui_fonts_free(UiFonts *f)
{
    DeleteObject(f->title); DeleteObject(f->art); DeleteObject(f->strip); DeleteObject(f->head);
    DeleteObject(f->body); DeleteObject(f->fine); DeleteObject(f->key);
    memset(f, 0, sizeof *f);
}

/* ---- into the picture ------------------------------------------------------------------------------------------ */
typedef struct { uint32_t *px; int w, h; RECT clip; } Surf;
static int surf(HDC dc, Surf *s)
{
    DIBSECTION d;
    if (GetObjectA(GetCurrentObject(dc, OBJ_BITMAP), sizeof d, &d) != sizeof d || d.dsBm.bmBitsPixel != 32 || !d.dsBm.bmBits) return 0;
    GdiFlush();                                     /* what GDI still has to draw is under this */
    s->px = (uint32_t *)d.dsBm.bmBits; s->w = d.dsBm.bmWidth; s->h = d.dsBm.bmHeight;
    if (GetClipBox(dc, &s->clip) == ERROR) SetRect(&s->clip, 0, 0, s->w, s->h);
    if (s->clip.left < 0) s->clip.left = 0;
    if (s->clip.top < 0) s->clip.top = 0;
    if (s->clip.right > s->w) s->clip.right = s->w;
    if (s->clip.bottom > s->h) s->clip.bottom = s->h;
    return 1;
}
static float sat(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float smooth(float a, float b, float v) { v = sat((v - a) / (b - a)); return v * v * (3 - 2 * v); }
static COLORREF lerpc(COLORREF a, COLORREF b, float t)
{
    t = sat(t);
    return RGB((int)(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t), (int)(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t),
               (int)(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t));
}
static void put(uint32_t *p, COLORREF c, float a)
{
    int k = (int)(sat(a) * 256), r = *p >> 16 & 255, g = *p >> 8 & 255, b = *p & 255;
    if (!k) return;
    r += (GetRValue(c) - r) * k >> 8; g += (GetGValue(c) - g) * k >> 8; b += (GetBValue(c) - b) * k >> 8;
    *p = (*p & 0xFF000000u) | (uint32_t)(r << 16 | g << 8 | b);
}

/* A slanted plate over r, its top edge further right: c0 to c1 downwards, or across. stroke > 0: only its edge, that thick. */
static float slant_of(const RECT *r) { return (r->bottom - r->top) * 0.32f; }
static void plate(HDC dc, const RECT *r, COLORREF c0, COLORREF c1, int across, float alpha, float stroke)
{
    Surf s;
    int x, y;
    float h = (float)(r->bottom - r->top), w = (float)(r->right - r->left), sl = slant_of(r);
    if (h <= 0 || w <= sl || !surf(dc, &s)) return;
    for (y = max(r->top, s.clip.top); y < min(r->bottom, s.clip.bottom); y++) {
        float t = (y - r->top + 0.5f) / h, x0 = r->left + sl * (1 - t), x1 = r->right - sl * t;
        int edge = stroke > 0 && (y - r->top < stroke || r->bottom - 1 - y < stroke);
        COLORREF c = lerpc(c0, c1, t);
        for (x = max((int)x0, s.clip.left); x < min((int)x1 + 1, s.clip.right); x++) {
            float a = sat(min(x + 1 - x0, x1 - x));
            if (stroke > 0 && !edge) a -= sat(min(x + 1 - x0 - stroke, x1 - stroke - x));
            if (a > 0) put(&s.px[(size_t)y * s.w + x], across ? lerpc(c0, c1, (x - x0) / w) : c, a * alpha);
        }
    }
}

/* ---- the scorched stone and the flame -------------------------------------------------------------------------- */
static float hash2(int x, int y, int k)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)k * 2246822519u;
    h = (h ^ h >> 13) * 1274126177u;
    return (float)((h ^ h >> 16) & 0xFFFFFF) / 16777216.0f;
}
static float noise(float x, float y, int k)
{
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = x - ix, fy = y - iy, a, b;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    a = hash2(ix, iy, k) + (hash2(ix + 1, iy, k) - hash2(ix, iy, k)) * fx;
    b = hash2(ix, iy + 1, k) + (hash2(ix + 1, iy + 1, k) - hash2(ix, iy + 1, k)) * fx;
    return a + (b - a) * fy;
}
static float fbm(float x, float y, int k)
{
    return noise(x, y, k) * 0.52f + noise(x * 2.1f, y * 2.1f, k + 1) * 0.27f + noise(x * 4.3f, y * 4.3f, k + 2) * 0.14f + noise(x * 8.7f, y * 8.7f, k + 3) * 0.07f;
}
static float cracks(float x, float y)               /* 0 in a crack: how far to the border between the two nearest stones */
{
    int ix = (int)floorf(x), iy = (int)floorf(y), i, j;
    float d1 = 9, d2 = 9;
    for (j = -1; j <= 1; j++)
        for (i = -1; i <= 1; i++) {
            float px = ix + i + hash2(ix + i, iy + j, 50) - x, py = iy + j + hash2(ix + i, iy + j, 51) - y, d = px * px + py * py;
            if (d < d1) { d2 = d1; d1 = d; } else if (d < d2) d2 = d;
        }
    return sqrtf(d2) - sqrtf(d1);
}
/* One point of the page. u, v: across and down, 0 to 1; asp: its width by its height. */
static uint32_t page_at(float u, float v, float asp)
{
    float x = u * asp, y = v, wx = fbm(x * 5, y * 5, 7) - 0.5f, wy = fbm(x * 5, y * 5, 17) - 0.5f;
    float st = 0.10f + 0.17f * fbm(x * 9, y * 9, 1) + 0.05f * noise(x * 90, y * 90, 5), cr = cracks(x * 5.2f + wx * 1.3f, y * 5.2f + wy * 1.3f);
    /* the flame: a crescent round the lower right, thin at both its ends */
    float cx = asp * 0.60f, cy = 0.42f, dx = x - cx, dy = y - cy, ang = atan2f(dy, dx), d = sqrtf(dx * dx + dy * dy) + wx * 0.05f;
    float dx2 = x - cx - asp * 0.085f, dy2 = y - cy + 0.10f, in = sqrtf(dx2 * dx2 + dy2 * dy2) + wy * 0.06f;
    float body = smooth(0.66f, 0.60f, d) * smooth(0.50f, 0.575f, in), str = fbm(ang * 3.2f, d * 26, 30), heat, glow, r, g, b, dim;
    /* and streaks flying off it to the upper right */
    float s1 = (x - asp) * 0.52f + (y + 0.02f) * 0.86f, along = sat((x - asp * 0.52f) / (asp * 0.48f));
    float fly = smooth(0.10f, 0.0f, fabsf(s1 + 0.03f + wy * 0.05f)) * smooth(0.0f, 0.7f, along) * smooth(0.30f, 0.62f, fbm(x * 3, s1 * 40, 40));
    dim = smooth(0.80f, 0.62f, u) * smooth(0.14f, 0.24f, v) * smooth(0.95f, 0.88f, v);                       /* lower where the settings stand on it */
    heat = body * (0.45f + 0.75f * str) * (1 - 0.34f * dim) + fly * 0.75f;
    glow = smooth(0.34f, 0.0f, fabsf(d - 0.60f)) * 0.30f * smooth(0.30f, 0.60f, in);
    st *= 0.35f + 0.65f * smooth(0.0f, 0.09f, cr);
    st *= 1.0f - 0.45f * smooth(0.35f, 0.95f, fabsf(u - 0.5f) + fabsf(v - 0.5f));
    r = st * 1.06f + glow * 0.62f; g = st * 0.98f + glow * 0.18f; b = st * 0.96f + glow * 0.03f;
    { float e = smooth(0.055f, 0.0f, cr) * glow * 2.6f; r += e; g += e * 0.36f; b += e * 0.05f; }          /* embers in the cracks beside it */
    if (heat > 0) {
        float k = sat(heat), hr = 0.72f + 0.30f * k, hg = 0.10f + 0.72f * k * k, hb = 0.02f + 0.26f * k * k * k * k, a = smooth(0.0f, 0.35f, heat);
        r += (hr - r) * a; g += (hg - g) * a; b += (hb - b) * a;
    }
    dim = 0.88f - 0.30f * dim * body; r *= dim; g *= dim; b *= dim;
    return (uint32_t)((int)(sat(r) * 255) << 16 | (int)(sat(g) * 255) << 8 | (int)(sat(b) * 255));
}
void ui_background(HDC dc, const RECT *r)
{
    static __declspec(thread) uint32_t *pic; static __declspec(thread) int pw, ph;        /* made once for each size; the board, the panel and the menu draw on threads of their own */
    int w = r->right - r->left, h = r->bottom - r->top, x, y;
    Surf s;
    if (w <= 0 || h <= 0 || !surf(dc, &s)) return;
    if (!pic || pw != w || ph != h) {
        int k = w / 640 + 1, gw = w / k + 2, gh = h / k + 2;              /* a large one from fewer points */
        uint32_t *g = (uint32_t *)malloc((size_t)gw * gh * 4), *n = (uint32_t *)malloc((size_t)w * h * 4);
        if (!g || !n) { free(g); free(n); return; }
        for (y = 0; y < gh; y++) for (x = 0; x < gw; x++) g[y * gw + x] = page_at((float)x * k / w, (float)y * k / h, (float)w / h);
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                const uint32_t *p = g + (y / k) * gw + x / k;
                int fx = x % k, fy = y % k, c, o = 0;
                for (c = 0; c < 24; c += 8)
                    o |= ((int)(p[0] >> c & 255) * (k - fx) * (k - fy) + (int)(p[1] >> c & 255) * fx * (k - fy)
                          + (int)(p[gw] >> c & 255) * (k - fx) * fy + (int)(p[gw + 1] >> c & 255) * fx * fy) / (k * k) << c;
                n[(size_t)y * w + x] = (uint32_t)o;
            }
        free(g); free(pic);
        pic = n; pw = w; ph = h;
    }
    for (y = max(r->top, s.clip.top); y < min(r->bottom, s.clip.bottom); y++)
        for (x = max(r->left, s.clip.left); x < min(r->right, s.clip.right); x++) s.px[(size_t)y * s.w + x] = pic[(size_t)(y - r->top) * w + x - r->left];
}

/* ---- the frame: two corners cut ---- */
static int cut_of(int w, int h) { return (w < h ? w : h) / 14; }
static float inside(int x, int y, int w, int h)     /* how far inside the page's edge */
{
    float n = (float)cut_of(w, h), a = (x + y - n) * 0.7071f, b = (w - 1 - x + h - 1 - y - n) * 0.7071f, d = (float)min(min(x, y), min(w - 1 - x, h - 1 - y));
    return min(d, min(a, b));
}
int ui_outside(int x, int y, int w, int h) { return inside(x, y, w, h) < 0; }
void ui_frame(HDC dc, const UiFonts *f, const RECT *r)
{
    int w = r->right - r->left, h = r->bottom - r->top, x, y;
    float t = 3 * f->s < 2 ? 2 : 3 * f->s;
    Surf s;
    if (!surf(dc, &s)) return;
    for (y = max(r->top, s.clip.top); y < min(r->bottom, s.clip.bottom); y++)
        for (x = max(r->left, s.clip.left); x < min(r->right, s.clip.right); x++) {
            float d = inside(x - r->left, y - r->top, w, h), k = (float)(x - r->left + y - r->top) / (w + h);
            if (d >= 0 && d < t) put(&s.px[(size_t)y * s.w + x], lerpc(UI_FLAME_HI, UI_EMBER, fabsf(k * 2 - 1) < 0.5f ? 0.35f + k * 0.5f : k), 1);
            else if (d >= t && d < t * 2) put(&s.px[(size_t)y * s.w + x], RGB(0, 0, 0), 0.65f);
        }
}

/* The port's sign, as its icon (resources/cvs2_icon.svg): a diamond, red and blue, split by where the two sides meet. */
static float crack_at(float y)                       /* where the split is at this height, in half widths */
{
    static const float P[7][2] = { { -0.86f, 0.07f }, { -0.61f, 0.12f }, { -0.32f, -0.05f }, { -0.02f, 0.16f }, { 0.25f, -0.06f }, { 0.56f, 0.12f }, { 0.84f, 0.07f } };
    int i;
    if (y <= P[0][0]) return P[0][1];
    for (i = 0; i < 6; i++) if (y < P[i + 1][0]) return P[i][1] + (P[i + 1][1] - P[i][1]) * (y - P[i][0]) / (P[i + 1][0] - P[i][0]);
    return P[6][1];
}
void ui_emblem(HDC dc, int cx, int cy, int rad)
{
    Surf s;
    int x, y;
    if (rad < 4 || !surf(dc, &s)) return;
    for (y = max(cy - rad * 2, s.clip.top); y < min(cy + rad * 2, s.clip.bottom); y++) {
        float dy = (y - cy + 0.5f) / rad / 1.08f, c = crack_at(dy);
        for (x = max(cx - rad * 2, s.clip.left); x < min(cx + rad * 2, s.clip.right); x++) {
            float dx = (x - cx + 0.5f) / rad / 1.08f, r = sqrtf(dx * dx + dy * dy), d = fabsf(dx) + fabsf(dy), aa = 1.6f / rad, off = fabsf(dx - c), ray, in, t;
            uint32_t *p = &s.px[(size_t)y * s.w + x];
            if (r > 1.8f) continue;
            put(p, UI_FLAME, 0.40f * smooth(1.8f, 0.7f, r));                                       /* its glow on the stone */
            put(p, RGB(14, 9, 8), smooth(1.0f + aa, 1.0f, d));
            in = smooth(0.93f + aa, 0.93f, d); t = sat(dy * 0.5f + 0.5f);
            put(p, dx < c ? lerpc(RGB(255, 90, 58), RGB(141, 10, 8), t) : lerpc(RGB(74, 163, 255), RGB(12, 33, 131), t), in);
            put(p, dx < c ? RGB(255, 177, 153) : RGB(182, 220, 255), 0.8f * in * smooth(0.87f - aa, 0.87f, d));      /* the edge */
            put(p, RGB(255, 178, 60), 0.85f * in * smooth(0.20f, 0.05f, off));
            put(p, RGB(255, 243, 176), in * smooth(0.055f + aa, 0.055f, off));
            ray = powf(fabsf(cosf((atan2f(dy, dx) + 0.19f) * 4)), 7);
            put(p, RGB(255, 236, 190), 0.8f * smooth(0.55f, 0.10f, r));
            put(p, RGB(255, 255, 255), smooth(0.15f + 0.40f * ray + aa, 0.15f + 0.40f * ray - 0.04f, r));
        }
    }
}

void ui_round(HDC dc, const RECT *r, int radius, COLORREF fill_c, COLORREF edge, int edge_w)
{
    HBRUSH br = CreateSolidBrush(fill_c);
    HPEN pen = CreatePen(PS_SOLID, edge_w > 0 ? edge_w : 1, edge_w > 0 ? edge : fill_c);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    RoundRect(dc, r->left, r->top, r->right, r->bottom, radius * 2, radius * 2);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

void ui_text(HDC dc, HFONT font, COLORREF color, const RECT *r, const char *s, UINT fmt)
{
    RECT t = *r;
    HGDIOBJ o = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    ui_drawtext(dc, s, -1, &t, fmt | DT_NOPREFIX);
    SelectObject(dc, o);
}

int ui_text_w(HDC dc, HFONT font, const char *s)
{
    SIZE sz;
    HGDIOBJ o = SelectObject(dc, font);
    ui_extent(dc, s, (int)strlen(s), &sz);
    SelectObject(dc, o);
    return sz.cx;
}

/* Spaced-out caps: one line, centred vertically, aligned by fmt's DT_LEFT, DT_CENTER or DT_RIGHT (DrawText does not allow for
 * the extra spacing when it aligns). */
static int spaced_w(HDC dc, HFONT font, const char *s, int extra)
{
    SIZE sz;
    HGDIOBJ o = SelectObject(dc, font);
    int old = SetTextCharacterExtra(dc, extra), n = (int)strlen(s);
    ui_extent(dc, s, n, &sz);
    SetTextCharacterExtra(dc, old);
    SelectObject(dc, o);
    return sz.cx - (n > 0 ? extra : 0);                 /* no spacing after the last letter */
}

static void spaced(HDC dc, HFONT font, COLORREF color, const RECT *r, const char *s, UINT fmt, int extra)
{
    TEXTMETRICA tm;
    HGDIOBJ o;
    int old, w = spaced_w(dc, font, s, extra), x, y;
    x = (fmt & DT_CENTER) ? (r->left + r->right - w) / 2 : (fmt & DT_RIGHT) ? r->right - w : r->left;
    o = SelectObject(dc, font);
    GetTextMetricsA(dc, &tm);
    y = (r->top + r->bottom - tm.tmHeight) / 2;
    old = SetTextCharacterExtra(dc, extra);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    ui_textout(dc, x, y, s, (int)strlen(s));
    SetTextCharacterExtra(dc, old);
    SelectObject(dc, o);
}

/* ---- type ------------------------------------------------------------------------------------------------------- */
/* Hot metal: dark round the letters, bright at the top, a hard line across the middle. */
void ui_title_text(HDC dc, HFONT font, const RECT *r, const char *str, UINT fmt, int outline)
{
    TEXTMETRICA tm;
    BITMAPINFO bi;
    void *bits = NULL;
    int n = (int)strlen(str), extra, tw, w, h, x, y, x0, y0, i, j;
    HDC m = CreateCompatibleDC(dc);
    HBITMAP bm;
    HGDIOBJ ob, of;
    uint8_t *wide;
    Surf s;
    extra = max(1, outline);                        /* slanted letters stand too close */
    tw = ui_text_w(dc, font, str) + extra * n;
    of = SelectObject(dc, font); GetTextMetricsA(dc, &tm); SelectObject(dc, of);
    w = tw + tm.tmHeight / 2 + outline * 4; h = tm.tmHeight + outline * 4;
    x0 = ((fmt & DT_CENTER) ? (r->left + r->right - tw) / 2 : (fmt & DT_RIGHT) ? r->right - tw : r->left) - outline * 2;
    y0 = (r->top + r->bottom - tm.tmHeight) / 2 - outline * 2;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    wide = (uint8_t *)calloc((size_t)w, (size_t)h);
    if (bm && bits && wide && surf(dc, &s)) {
        const uint32_t *g = (const uint32_t *)bits;
        float top = (float)(outline * 2 + tm.tmInternalLeading), hgt = (float)(tm.tmAscent - tm.tmInternalLeading);
        ob = SelectObject(m, bm); of = SelectObject(m, font);
        SetBkMode(m, TRANSPARENT); SetTextColor(m, RGB(255, 255, 255)); SetTextCharacterExtra(m, extra);
        ui_textout(m, outline * 2, outline * 2, str, n);
        GdiFlush();
        for (y = 0; y < h; y++)                     /* the letters made wider, for the dark round them */
            for (x = 0; x < w; x++) {
                int v = g[y * w + x] >> 8 & 255;
                if (v) for (j = -outline; j <= outline; j++) for (i = -outline; i <= outline; i++)
                    if (i * i + j * j <= outline * outline + 1 && x + i >= 0 && x + i < w && y + j >= 0 && y + j < h && wide[(y + j) * w + x + i] < v) wide[(y + j) * w + x + i] = (uint8_t)v;
            }
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                int X = x0 + x, Y = y0 + y;
                float t = (y - top) / hgt;
                COLORREF c = t < 0.52f ? lerpc(RGB(255, 250, 214), RGB(255, 186, 48), t / 0.52f) : lerpc(RGB(206, 62, 6), RGB(255, 158, 32), (t - 0.52f) / 0.48f);
                uint32_t *p;
                if (X < s.clip.left || X >= s.clip.right || Y < s.clip.top || Y >= s.clip.bottom) continue;
                p = &s.px[(size_t)Y * s.w + X];
                if (x >= outline && y >= outline) put(p, RGB(0, 0, 0), wide[(y - outline) * w + x - outline] / 255.0f * 0.6f);
                put(p, RGB(26, 10, 6), wide[y * w + x] / 255.0f);
                put(p, c, (g[y * w + x] >> 8 & 255) / 255.0f);
            }
        SelectObject(m, ob); SelectObject(m, of);
    }
    free(wide);
    if (bm) DeleteObject(bm);
    DeleteDC(m);
}


/* A name or a short word that must stand out on anything: a dark edge round the letters, a trace of ember below them. */
void ui_edge_text(HDC dc, HFONT font, COLORREF c, const RECT *r, const char *s, UINT fmt, int edge)
{
    static const signed char D[12][2] = { { -2, -1 }, { -2, 1 }, { 2, -1 }, { 2, 1 }, { -1, -2 }, { 1, -2 }, { -1, 2 }, { 1, 2 }, { -2, 0 }, { 2, 0 }, { 0, -2 }, { 0, 2 } };
    TEXTMETRICA tm; SIZE sz; HGDIOBJ o = SelectObject(dc, font); int n = (int)strlen(s), x, y, i, k;
    ui_extent(dc, s, n, &sz); GetTextMetricsA(dc, &tm);
    x = (fmt & DT_CENTER) ? (r->left + r->right - sz.cx) / 2 : (fmt & DT_RIGHT) ? r->right - sz.cx - edge : r->left + edge;
    y = (r->top + r->bottom - tm.tmHeight) / 2;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(96, 22, 8)); ui_textout(dc, x + edge, y + edge * 2, s, n);
    SetTextColor(dc, RGB(12, 8, 7));
    for (k = 1; k <= max(edge, 1); k++) for (i = 0; i < 12; i++) ui_textout(dc, x + D[i][0] * k / 2, y + D[i][1] * k / 2, s, n);
    SetTextColor(dc, c); ui_textout(dc, x, y, s, n);
    SelectObject(dc, o);
}
/* s cut to fit, with an ellipsis, between two letters and never inside one. */
void ui_fit(HDC dc, HFONT font, char *s, size_t cap, int room)
{
    size_t n = strlen(s);
    if (ui_text_w(dc, font, s) <= room) return;
    while (n > 1) {
        do n--; while (n && ((unsigned char)s[n] & 0xC0) == 0x80);
        if (n + 3 >= cap) continue;
        strcpy(s + n, ".."); if (ui_text_w(dc, font, s) <= room) return;
        s[n] = 0;
    }
}
/* The slanted plate for others to draw on: from c0 at the top (or the left) to c1. */
void ui_plate(HDC dc, const RECT *r, COLORREF c0, COLORREF c1, int across, float alpha, float stroke) { plate(dc, r, c0, c1, across, alpha, stroke); }

/* Signs beside the name of a player who holds a match back. UI_WEAK_NET: a wave that breaks up; UI_SLOW_PC: an hourglass of embers. From x,
 * centred on cy, h high; the width, and drawn if draw. */
int ui_trouble_icons(HDC dc, int x, int cy, int h, int flags, int draw)
{
    int x0 = x, gap = max(2, h / 5), w = h * 11 / 10, k, i, j; Surf s;
    for (k = 1; k <= 2; k++) {
        if (!(flags & k)) continue;
        if (draw && surf(dc, &s))
            for (j = max(cy - h / 2, s.clip.top); j < min(cy - h / 2 + h, s.clip.bottom); j++)
                for (i = max(x, s.clip.left); i < min(x + w, s.clip.right); i++) {
                    float u = (i - x + 0.5f) / w * 2 - 1, v = (j - (cy - h / 2) + 0.5f) / h * 2 - 1, aa = 2.5f / h, e;
                    uint32_t *p = &s.px[(size_t)j * s.w + i];
                    e = fabsf(u) + fabsf(v);                          /* a diamond, as the game's own frames for a fighter */
                    put(p, RGB(12, 8, 7), smooth(1.0f + aa, 1.0f, e));
                    if (e > 0.97f) continue;
                    put(p, k == 1 ? UI_RED_HOT : UI_FLAME_HI, smooth(0.80f - aa, 0.80f + aa, e));
                    if (e > 0.72f) continue;
                    if (k == 1) {                                     /* one bar of three alight */
                        int b = u < -0.16f ? 0 : u < 0.16f ? 1 : 2; float bx = fabsf(u - (b - 1) * 0.32f), top = 0.10f - b * 0.26f;
                        if (bx < 0.11f && v < 0.34f && v > top) put(p, b ? RGB(96, 84, 76) : UI_RED_HOT, 1);
                    } else {
                        float hw = fabsf(v) * 0.55f + 0.05f;
                        if (fabsf(v) < 0.46f && fabsf(u) < hw) put(p, v > 0.12f || (v < 0 && v > -0.20f) ? UI_FLAME : RGB(96, 84, 76), 1);
                    }
                }
        x += w + gap;
    }
    return x > x0 ? x - x0 - gap : 0;
}

void ui_header(HDC dc, const UiFonts *f, const RECT *band, const char *above, const char *title)
{
    RECT t = *band;
    int rad = (band->bottom - band->top) * 36 / 100, sh = ui_px(f, 18);
    ui_emblem(dc, band->left + rad, (band->top + band->bottom) / 2, rad);
    t.left += rad * 2 + ui_px(f, 16);
    t.bottom = t.top + sh;
    spaced(dc, f->strip, UI_FLAME_HI, &t, above, DT_LEFT, ui_px(f, 3));
    t.top = t.bottom; t.bottom = band->bottom;
    ui_title_text(dc, f->title, &t, title, DT_LEFT, max(1, ui_px(f, 2)));
}

/* Text on a chosen thing's flame is dark; on the dark plates it is light. */
void ui_tabs(HDC dc, const UiFonts *f, const RECT *band, const char *const *tabs, int n, int active, int hover, RECT *rects)
{
    int i, sl = (int)((band->bottom - band->top) * 0.32f), w = (band->right - band->left - sl) / n;
    for (i = 0; i < n; i++) {
        RECT r;
        SetRect(&r, band->left + i * w, band->top, band->left + (i + 1) * w + sl - ui_px(f, 5), band->bottom);
        if (i == active) plate(dc, &r, UI_FLAME_HI, UI_FLAME, 0, 1, 0);
        else plate(dc, &r, i == hover ? UI_PLATE_HOT : UI_PLATE, UI_INK, 0, 0.88f, 0);
        if (i != active) plate(dc, &r, i == hover ? UI_FLAME : UI_EDGE, i == hover ? UI_FLAME : UI_EDGE, 0, 0.8f, 1);
        SIZE z; HGDIOBJ of = SelectObject(dc, f->head); ui_extent(dc, tabs[i], -1, &z); SelectObject(dc, of);     /* a wide font: closer together */
        spaced(dc, f->head, i == active ? UI_INK : i == hover ? UI_WHITE : UI_TEXT, &r, tabs[i], DT_CENTER, z.cx + (int)strlen(tabs[i]) * ui_px(f, 1) > w - sl ? (z.cx > w - sl ? -ui_px(f, 1) : 0) : ui_px(f, 1));
        if (rects) rects[i] = r;
    }
}

void ui_section(HDC dc, const UiFonts *f, const RECT *row, const char *text)
{
    RECT m = *row, t = *row;
    int w = spaced_w(dc, f->head, text, ui_px(f, 1)), mid = (row->top + row->bottom) / 2 + ui_px(f, 1), k;
    InflateRect(&m, 0, -ui_px(f, 6));
    for (k = 0; k < 2; k++) {                       /* two slashes of flame */
        m.right = m.left + ui_px(f, 14);
        plate(dc, &m, UI_FLAME_HI, UI_EMBER, 0, 1, 0);
        OffsetRect(&m, ui_px(f, 9), 0);
    }
    t.left = m.left + ui_px(f, 10);
    spaced(dc, f->head, RGB(0, 0, 0), (OffsetRect(&t, 1, 1), &t), text, DT_LEFT, ui_px(f, 1));
    spaced(dc, f->head, UI_FLAME_HI, (OffsetRect(&t, -1, -1), &t), text, DT_LEFT, ui_px(f, 1));
    SetRect(&m, t.left + w + ui_px(f, 12), mid - 1, row->right, mid + max(1, ui_px(f, 1)));
    {   /* a line that burns out */
        Surf s;
        int x, y;
        if (surf(dc, &s))
            for (y = max(m.top, s.clip.top); y < min(m.bottom, s.clip.bottom); y++)
                for (x = max(m.left, s.clip.left); x < min(m.right, s.clip.right); x++)
                    put(&s.px[(size_t)y * s.w + x], UI_FLAME, 0.9f * (1 - (float)(x - m.left) / (m.right - m.left)));
    }
}

static void chevron(HDC dc, int cx, int cy, int s, int dir, COLORREF c)
{
    HPEN pen = CreatePen(PS_SOLID, max(2, s / 2), c);
    HGDIOBJ op = SelectObject(dc, pen);
    MoveToEx(dc, cx - dir * s / 2, cy - s, NULL); LineTo(dc, cx + dir * s / 2, cy); LineTo(dc, cx - dir * (s / 2 + 1), cy + s + 1);
    SelectObject(dc, op);
    DeleteObject(pen);
}

int ui_value_pct = 48;
void ui_option_row(HDC dc, const UiFonts *f, const RECT *row, const char *label, const char *value, int selected, int hover, int disabled,
                   int arrows, RECT *left, RECT *right)
{
    RECT lr = *row, l, rr, v, hot;
    int w = row->right - row->left, bw = w * ui_value_pct / 100, a = row->bottom - row->top;
    COLORREF arrow = selected || hover ? UI_FLAME_HI : UI_EDGE;
    plate(dc, row, hover ? UI_PLATE_HOT : UI_PLATE, UI_INK, 0, disabled ? 0.80f : 0.92f, 0);
    if (selected) {                                 /* the flame runs in from the left */
        hot = *row; hot.right = row->right - bw + a / 2;
        plate(dc, &hot, UI_FLAME_HI, UI_FLAME, 1, 1, 0);
        plate(dc, row, UI_FLAME_HI, UI_FLAME, 1, 1, (float)max(2, ui_px(f, 2)));
    } else
        plate(dc, row, hover ? UI_FLAME : UI_EDGE, hover ? UI_FLAME : UI_EDGE, 0, disabled ? 0.3f : 0.6f, 1);
    lr.left += ui_px(f, 20);
    lr.right = row->right - bw;
    ui_text(dc, selected ? f->key : f->body, disabled ? UI_DIM : selected ? UI_INK : UI_TEXT, &lr, label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SetRect(&l, row->right - bw + a / 2, row->top, row->right - bw + a * 3 / 2, row->bottom);
    SetRect(&rr, row->right - a * 3 / 2, row->top, row->right - a / 2, row->bottom);
    if (!disabled && arrows) {
        chevron(dc, (l.left + l.right) / 2, (l.top + l.bottom) / 2, ui_px(f, 5), -1, arrow);
        chevron(dc, (rr.left + rr.right) / 2, (rr.top + rr.bottom) / 2, ui_px(f, 5), 1, arrow);
    }
    SetRect(&v, l.right, row->top, rr.left, row->bottom);
    ui_text(dc, f->key, disabled ? UI_DIM : selected ? UI_FLAME_HI : UI_WHITE, &v, value, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (disabled || !arrows) { SetRectEmpty(&l); SetRectEmpty(&rr); }
    if (left) *left = l;
    if (right) *right = rr;
}

/* A level as a fight's gauge: 20 slanted cells, hotter towards the end. */
void ui_gauge(HDC dc, const UiFonts *f, const RECT *r, int pct, int hot)
{
    int i, w = r->right - r->left, gap = max(1, ui_px(f, 2));
    for (i = 0; i < 20; i++) {
        RECT c;
        COLORREF k = i < 10 ? lerpc(UI_FLAME_HI, UI_FLAME, i / 10.0f) : lerpc(UI_FLAME, RGB(236, 48, 16), (i - 10) / 9.0f);
        int sl = (int)slant_of(r);
        SetRect(&c, r->left + (w - sl) * i / 20, r->top, r->left + (w - sl) * (i + 1) / 20 + sl - gap, r->bottom);
        if (i * 5 < pct) plate(dc, &c, lerpc(k, RGB(255, 255, 230), hot ? 0.45f : 0.25f), k, 0, 1, 0);
        else plate(dc, &c, RGB(70, 62, 56), RGB(34, 29, 27), 0, 0.9f, 0);
    }
}

/* The font for a button's text in "room" pixels: closer letters first, then the smaller fonts. */
static HFONT button_font(HDC dc, const UiFonts *f, const char *text, int room, int *ex)
{
    *ex = ui_px(f, 2);
    if (spaced_w(dc, f->head, text, *ex) <= room) return f->head;
    *ex = 0;
    if (spaced_w(dc, f->head, text, 0) <= room) return f->head;
    return spaced_w(dc, f->body, text, 0) <= room ? f->body : f->fine;
}

void ui_button(HDC dc, const UiFonts *f, const RECT *r, const char *text, int primary, int selected, int hover)
{
    int ex;
    HFONT font = button_font(dc, f, text, r->right - r->left - ui_px(f, 28), &ex);
    if (selected) plate(dc, r, UI_FLAME_HI, UI_FLAME, 0, 1, 0);
    else if (primary) plate(dc, r, hover ? RGB(236, 62, 26) : UI_EMBER, RGB(92, 14, 8), 0, 0.95f, 0);
    else plate(dc, r, hover ? RGB(112, 102, 92) : RGB(82, 74, 68), UI_PLATE, 0, 0.95f, 0);
    plate(dc, r, selected ? UI_WHITE : hover ? UI_FLAME_HI : primary ? RGB(255, 120, 72) : UI_EDGE, selected ? UI_WHITE : hover ? UI_FLAME : UI_EDGE, 0, 0.9f,
          (float)max(1, ui_px(f, selected ? 2 : 1)));
    spaced(dc, font, selected ? UI_INK : UI_WHITE, r, text, DT_CENTER, ex);
}

/* A small key or a panel to type into. */
void ui_cell(HDC dc, const UiFonts *f, const RECT *r, const char *text, int selected, int hover)
{
    if (selected) plate(dc, r, UI_FLAME_HI, UI_FLAME, 0, 1, 0);
    else { plate(dc, r, hover ? UI_PLATE_HOT : UI_PLATE, UI_INK, 0, 0.92f, 0); plate(dc, r, hover ? UI_FLAME : UI_EDGE, hover ? UI_FLAME : UI_EDGE, 0, 0.8f, 1); }
    ui_text(dc, f->key, selected ? UI_INK : UI_WHITE, r, text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

/* Smoked glass for text to stand on: straight sides, a line of flame along its top. */
void ui_panel(HDC dc, const UiFonts *f, const RECT *r)
{
    Surf s;
    int x, y, t = max(2, ui_px(f, 2));
    if (!surf(dc, &s)) return;
    for (y = max(r->top, s.clip.top); y < min(r->bottom, s.clip.bottom); y++)
        for (x = max(r->left, s.clip.left); x < min(r->right, s.clip.right); x++) {
            uint32_t *p = &s.px[(size_t)y * s.w + x];
            if (y - r->top < t) put(p, lerpc(UI_FLAME_HI, UI_EMBER, (float)(x - r->left) / (r->right - r->left)), 1);
            else put(p, UI_INK, 0.80f);
        }
}

/* ---- button prompts ------------------------------------------------------------------------------------------ */
static void pen_line(HDC dc, int x0, int y0, int x1, int y1) { MoveToEx(dc, x0, y0, NULL); LineTo(dc, x1, y1); }

/* A face button: a dark disc, its ring and mark in the pad's colours. k: 0 bottom, 1 right, 2 left, 3 top. */
static void face(HDC dc, const UiFonts *f, int cx, int cy, int rad, int k, int style)
{
    static const COLORREF XB[4] = { RGB(96, 200, 72), RGB(236, 64, 56), RGB(64, 150, 255), RGB(255, 206, 36) };
    static const COLORREF PS[4] = { RGB(124, 178, 232), RGB(255, 102, 102), RGB(255, 105, 240), RGB(64, 224, 176) };
    static const char XL[4] = { 'A', 'B', 'X', 'Y' }, NL[4] = { 'B', 'A', 'Y', 'X' };   /* Nintendo: by place too */
    int ps = style == PR_PS4 || style == PR_PS5, nin = style == PR_NINTENDO, retro = style == PR_RETRO;
    COLORREF c = ps ? PS[k] : nin || retro ? RGB(236, 238, 246) : XB[k];
    int lw = ui_px(f, 2) > 1 ? ui_px(f, 2) : 1;
    HBRUSH br = CreateSolidBrush(RGB(14, 14, 22));
    HPEN pen = CreatePen(PS_SOLID, lw, c);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    Ellipse(dc, cx - rad, cy - rad, cx + rad + 1, cy + rad + 1);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(br); DeleteObject(pen);
    if (ps) {                                       /* the shapes, drawn: no font has them all */
        int s = rad * 45 / 100, w = rad / 5 > 1 ? rad / 5 : 1;
        HPEN mp = CreatePen(PS_SOLID, w, c);
        HGDIOBJ mo = SelectObject(dc, mp), mb = SelectObject(dc, GetStockObject(NULL_BRUSH));
        if (k == 0) { pen_line(dc, cx - s, cy - s, cx + s, cy + s); pen_line(dc, cx - s, cy + s, cx + s, cy - s); }
        else if (k == 1) Ellipse(dc, cx - s, cy - s, cx + s + 1, cy + s + 1);
        else if (k == 2) Rectangle(dc, cx - s * 9 / 10, cy - s * 9 / 10, cx + s * 9 / 10 + 1, cy + s * 9 / 10 + 1);
        else { POINT t[4] = { { cx, cy - s }, { cx + s, cy + s * 7 / 10 }, { cx - s, cy + s * 7 / 10 }, { cx, cy - s } }; Polyline(dc, t, 4); }
        SelectObject(dc, mo); SelectObject(dc, mb);
        DeleteObject(mp);
    } else {
        RECT t;
        char s[2] = { nin ? NL[k] : XL[k], 0 };
        SetRect(&t, cx - rad, cy - rad, cx + rad + 1, cy + rad + 1);
        ui_text(dc, f->key, c, &t, s, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
}

/* A pill with a word in it (LB, L1, ZL, OPTIONS, +), or a key cap (light, dark letters). */
static int pill(HDC dc, const UiFonts *f, int x, int cy, int h, const char *text, int key, int draw)
{
    HFONT font = h >= ui_px(f, 22) ? f->key : f->fine;
    HGDIOBJ of = SelectObject(dc, font);
    SIZE sz;
    int w;
    ui_extent(dc, text, (int)strlen(text), &sz);
    SelectObject(dc, of);
    w = sz.cx + h * 6 / 10;
    if (w < h) w = h;
    if (draw) {
        RECT r;
        SetRect(&r, x, cy - h / 2, x + w, cy - h / 2 + h);
        ui_round(dc, &r, h / 3, key ? RGB(236, 226, 208) : RGB(20, 16, 14), key ? RGB(150, 132, 108) : UI_EDGE, 1);
        ui_text(dc, font, key ? RGB(34, 22, 14) : UI_WHITE, &r, text, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    return w;
}

int ui_face_swap, ui_pad_model;

/* What a pad of this style calls a bumper, trigger, START or BACK; NULL for anything else. */
const char *ui_prompt_word(const char *tok, int style)
{
    static const char *const NAME[] = { "LB", "RB", "LT", "RT", "START", "BACK", "DPAD", "L3", "R3" };
    static const char *const XBW[] = { "LB", "RB", "LT", "RT", "MENU", "VIEW", "D-PAD", "LS", "RS" };
    static const char *const PSW[] = { "L1", "R1", "L2", "R2", "OPTIONS", "SHARE", "D-PAD", "L3", "R3" };
    static const char *const REW[] = { "L1", "R1", "L2", "R2", "START", "SELECT", "D-PAD", "L3", "R3" };
    static const char *const NIW[] = { "L", "R", "ZL", "ZR", "+", "-", "D-PAD", "LS", "RS" };
    int k;
    for (k = 0; k < 9; k++)
        if (!strcmp(tok, NAME[k])) {
            if (k == 5 && style == PR_PS5) return "CREATE";
            if (style == PR_XBOX && ui_pad_model && (k == 4 || k == 5)) return NAME[k];      /* an Xbox 360 pad has START and BACK */
            return style == PR_RETRO ? REW[k] : style == PR_NINTENDO ? NIW[k] : style == PR_PS4 || style == PR_PS5 ? PSW[k] : XBW[k];
        }
    return NULL;
}

int ui_prompt_icon(HDC dc, const UiFonts *f, int x, int cy, int h, const char *tok, int style, int draw)
{
    const char *w;
    int k;
    if (!strncmp(tok, "k:", 2)) return pill(dc, f, x, cy, h, tok + 2, 1, draw);
    if (style == PR_KEYS) style = PR_XBOX;          /* a pad's button with the keyboard in use: the Xbox one */
    if (tok[0] && !tok[1] && strchr("ABXY", tok[0])) {
        k = tok[0] == 'A' ? 0 : tok[0] == 'B' ? 1 : tok[0] == 'X' ? 2 : 3;
        if ((ui_face_swap & 1) && k < 2) k ^= 1;       /* swapped: the button pressed for it */
        if ((ui_face_swap & 2) && k >= 2) k = 5 - k;
        if (draw) face(dc, f, x + h / 2, cy, h / 2, k, style);
        return h;
    }
    if ((w = ui_prompt_word(tok, style)) != NULL) return pill(dc, f, x, cy, h, w, 0, draw);
    return pill(dc, f, x, cy, h, tok, 0, draw);     /* anything else: its own word */
}

/* One piece of prompt text: a run of words, or an icon ({...}). */
typedef struct { const char *p; int n, icon, w; } Piece;

void ui_prompt_text(HDC dc, const UiFonts *f, HFONT font, COLORREF color, const RECT *r, const char *s, UINT fmt, int style)
{
    Piece pc[160];
    int np = 0, i, lh, ih, sp, maxw = r->right - r->left, lines = 0, y;
    int ls[40], le[40], lw[40];                     /* each line's first and end piece, and width */
    TEXTMETRICA tm;
    HGDIOBJ of = SelectObject(dc, font);
    char tok[32];
    GetTextMetricsA(dc, &tm);
    lh = tm.tmHeight; ih = lh * 11 / 10; if (ih < ui_px(f, 14)) ih = ui_px(f, 14);
    if (ih > lh) lh = ih + ui_px(f, 2);
    { SIZE z; ui_extent(dc, " ", 1, &z); sp = z.cx; }
    /* the pieces: words (with the spaces after them) and icons */
    while (*s && np < 160) {
        const char *e;
        if (*s == '{' && (e = strchr(s, '}')) != NULL && e - s - 1 > 0 && e - s - 1 < (int)sizeof tok) {
            memcpy(tok, s + 1, (size_t)(e - s - 1)); tok[e - s - 1] = 0;
            pc[np].p = s + 1; pc[np].n = (int)(e - s - 1); pc[np].icon = 1;
            pc[np].w = ui_prompt_icon(dc, f, 0, 0, ih, tok, style, 0);
            SelectObject(dc, font);
            np++; s = e + 1;
            continue;
        }
        e = s;
        while (*e && *e != '{' && *e != ' ' && *e != '\n') e++;
        while (*e == ' ') e++;
        if (e == s) e = s + 1;                      /* a lone '{' or a new line */
        {
            SIZE z;
            ui_extent(dc, s, (int)(e - s), &z);
            pc[np].p = s; pc[np].n = (int)(e - s); pc[np].icon = 0; pc[np].w = z.cx;
        }
        np++; s = e;
    }
    /* the lines */
    for (i = 0; i < np && lines < 40; ) {
        int w = 0, j = i;
        while (j < np) {
            int add = pc[j].w + (pc[j].icon ? sp / 2 : 0);
            if (!pc[j].icon && pc[j].n == 1 && pc[j].p[0] == '\n') { j++; break; }
            if ((fmt & DT_WORDBREAK) && w + add > maxw && j > i) break;
            w += add; j++;
        }
        ls[lines] = i; le[lines] = j; lw[lines] = w; lines++;
        i = j;
    }
    y = r->top;
    if (fmt & DT_VCENTER) y = (r->top + r->bottom - lines * lh) / 2;
    for (i = 0; i < lines; i++, y += lh) {
        int x = r->left, j, cy = y + lh / 2;
        if (y + lh > r->bottom + lh / 3 && i) break;
        if (fmt & DT_CENTER) x = r->left + (maxw - lw[i]) / 2;
        else if (fmt & DT_RIGHT) x = r->right - lw[i];
        for (j = ls[i]; j < le[i]; j++) {
            if (pc[j].icon) {
                memcpy(tok, pc[j].p, (size_t)pc[j].n); tok[pc[j].n] = 0;
                ui_prompt_icon(dc, f, x, cy, ih, tok, style, 1);
                SelectObject(dc, font);
                x += pc[j].w + sp / 2;
            } else if (!(pc[j].n == 1 && pc[j].p[0] == '\n')) {
                RECT t;
                SetRect(&t, x, y, x + pc[j].w + 2, y + lh);
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, color);
                ui_drawtext(dc, pc[j].p, pc[j].n, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
                x += pc[j].w;
            }
        }
    }
    SelectObject(dc, of);
}

int ui_note_box(HDC dc, const UiFonts *f, const RECT *r, const char *text)
{
    RECT t = *r, box = *r;
    int pad = ui_px(f, 14), up = ui_px(f, 10);
    HGDIOBJ o = SelectObject(dc, f->body);
    InflateRect(&t, -pad, 0);
    t.top += up;
    ui_drawtext(dc, text, -1, &t, DT_LEFT | DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
    SelectObject(dc, o);
    t.right = r->right - pad;
    box.bottom = t.bottom + up;
    ui_panel(dc, f, &box);
    ui_text(dc, f->body, UI_TEXT, &t, text, DT_LEFT | DT_WORDBREAK);
    return box.bottom - box.top;
}

/* "BACK+Y": two pad buttons at once. */
static int combo_icon(HDC dc, const UiFonts *f, int x, int cy, int h, const char *tok, int style, int draw)
{
    const char *plus = strchr(tok, '+'); char a[12]; int w, gap = max(2, h / 5); RECT r;
    if (!plus) return ui_prompt_icon(dc, f, x, cy, h, tok, style, draw);
    snprintf(a, sizeof a, "%.*s", (int)(plus - tok), tok);
    w = ui_prompt_icon(dc, f, x, cy, h, a, style, draw) + gap;
    SetRect(&r, x + w, cy - h, x + w + ui_text_w(dc, f->head, "+"), cy + h);
    if (draw) ui_text(dc, f->head, UI_WHITE, &r, "+", DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    w += r.right - r.left + gap;
    return w + ui_prompt_icon(dc, f, x + w, cy, h, plus + 1, style, draw);
}
/* ui_button with the pad's button before its text; none for the keyboard. */
void ui_button_glyph(HDC dc, const UiFonts *f, const RECT *r, const char *text, const char *tok, int style, int primary, int selected, int hover)
{
    int ex, h = (r->bottom - r->top) * 6 / 10, gap = ui_px(f, 10), iw, x; HFONT font; RECT t = *r;
    if (style == PR_KEYS || !tok || !tok[0]) { ui_button(dc, f, r, text, primary, selected, hover); return; }
    iw = combo_icon(dc, f, 0, 0, h, tok, style, 0);
    font = button_font(dc, f, text, r->right - r->left - ui_px(f, 28) - iw - gap, &ex);
    x = (r->left + r->right - iw - gap - spaced_w(dc, font, text, ex)) / 2;
    ui_button(dc, f, r, "", primary, selected, hover);
    combo_icon(dc, f, x, (r->top + r->bottom) / 2, h, tok, style, 1);
    t.left = x + iw + gap;
    spaced(dc, font, selected ? UI_INK : UI_WHITE, &t, text, DT_LEFT, ex);
}

/* ---- the device itself, as line art (scripts/make_pad_art.py draws it, cvs2_pads.h has it) ------------------------- */
#include "cvs2_pads.h"

static void art_draw(HDC dc, int which, int cx, int cy, int half, const char *lit)
{
    static const COLORREF FILL[7] = { 0, 0, RGB(14, 10, 9), RGB(66, 56, 50), RGB(24, 22, 27), RGB(88, 77, 68), RGB(150, 138, 122) };
    const float k = half / 10000.0f;
    int i, j, x, y, W = half * 2 + half / 4 + 8, H = W;                     /* a little room round it, for the glow */
    float *dist;
    unsigned char *in;
    Surf s;
    if (half < 24 || !surf(dc, &s)) return;
    dist = malloc((size_t)W * H * sizeof *dist);                            /* for the shape in hand: how far to its line, squared; */
    in = malloc((size_t)(W + 1) * H);                                       /* and where its inside starts and stops, line by line */
    if (!dist || !in) { free(dist); free(in); return; }
    for (i = 0; i < ART[which].n; i++) {
        const ArtShape *a = &ART_SH[ART[which].first + i];
        const int16_t (*p)[2] = ART_PT + a->at;
        int on = lit && lit[0] && !strcmp(lit, a->part), x0, y0, x1, y1;
        float w = a->w * 0.5f * k, pad, fx0 = 1e9f, fy0 = 1e9f, fx1 = -1e9f, fy1 = -1e9f, r = a->kind == 2 ? p[1][0] * k : 0;
        if (!on && !a->fill && !a->w) continue;
        if (w > 0 && w < 0.45f) w = 0.45f;                                  /* never thinner than a pixel, nearly */
        pad = w + 2 + (on ? 0.09f * half : 0);
        for (j = 0; j < (a->kind == 2 ? 1 : a->n); j++) {
            float px = p[j][0] * k + W * 0.5f, py = p[j][1] * k + H * 0.5f;
            fx0 = min(fx0, px - r); fx1 = max(fx1, px + r); fy0 = min(fy0, py - r); fy1 = max(fy1, py + r);
        }
        x0 = max(0, (int)(fx0 - pad)); y0 = max(0, (int)(fy0 - pad)); x1 = min(W, (int)(fx1 + pad) + 1); y1 = min(H, (int)(fy1 + pad) + 1);
        for (y = y0; y < y1; y++) { for (x = x0; x < x1; x++) dist[y * W + x] = 1e9f; memset(in + (size_t)y * (W + 1) + x0, 0, (size_t)max(0, x1 - x0 + 1)); }
        if (a->kind != 2) for (j = a->kind ? 1 : 0; j < a->n; j++) {        /* each edge: only the pixels near it */
            const int16_t *q = p[j ? j - 1 : a->n - 1], *e = p[j];
            float ax = q[0] * k + W * 0.5f, ay = q[1] * k + H * 0.5f, bx = e[0] * k + W * 0.5f, by = e[1] * k + H * 0.5f, vx = bx - ax, vy = by - ay, l = vx * vx + vy * vy;
            int ex0 = max(x0, (int)(min(ax, bx) - pad)), ex1 = min(x1, (int)(max(ax, bx) + pad) + 1), ey0 = max(y0, (int)(min(ay, by) - pad)), ey1 = min(y1, (int)(max(ay, by) + pad) + 1);
            for (y = ey0; y < ey1; y++) {
                float wy = y + 0.5f - ay, *o = dist + (size_t)y * W;
                for (x = ex0; x < ex1; x++) {
                    float wx = x + 0.5f - ax, t = l > 0 ? sat((wx * vx + wy * vy) / l) : 0, dx = wx - vx * t, dy = wy - vy * t, d = dx * dx + dy * dy;
                    if (d < o[x]) o[x] = d;
                }
                if (!a->kind && (ay > y + 0.5f) != (by > y + 0.5f)) in[(size_t)y * (W + 1) + min(x1, max(x0, (int)ceilf(ax + wy * vx / vy - 0.5f)))] ^= 1;
            }
        }
        for (y = y0; y < y1; y++) {
            int sy = y + cy - H / 2, c = 0;
            float t = y / (float)H;
            COLORREF line = a->line == 1 ? lerpc(UI_FLAME_HI, UI_FLAME, sat(t * 1.5f - 0.25f)) : a->line == 2 ? FILL[6] : RGB(a->line >> 16, a->line >> 8 & 255, a->line & 255), fill = a->fill == 1 ? lerpc(RGB(78, 65, 56), RGB(25, 20, 18), sat(t * 1.5f - 0.25f)) : FILL[a->fill];
            for (x = x0; x < x1; x++) {
                int sx = x + cx - W / 2;
                float d, e, f;
                uint32_t *q;
                if (a->kind == 2) { float dx = x + 0.5f - (p[0][0] * k + W * 0.5f), dy = y + 0.5f - (p[0][1] * k + H * 0.5f); d = sqrtf(dx * dx + dy * dy) - r; c = d < 0; d = fabsf(d); }
                else { c ^= in[(size_t)y * (W + 1) + x]; d = dist[y * W + x]; d = d < 1e8f ? sqrtf(d) : 1e4f; }
                if (sx < s.clip.left || sx >= s.clip.right || sy < s.clip.top || sy >= s.clip.bottom) continue;
                q = &s.px[(size_t)sy * s.w + sx];
                e = a->w ? sat(w - d + 0.5f) : 0; f = a->kind == 1 ? 0 : sat((c ? d : -d) + 0.5f);
                if (on) {
                    if (!c) { float g = 1 - sat(d / (0.09f * half)); put(q, UI_FLAME, 0.60f * g * g); }
                    put(q, UI_FLAME_HI, f); put(q, UI_WHITE, e);
                } else {
                    if (a->fill && f > 0) put(q, fill, f);
                    if (e > 0) put(q, line, e);
                }
            }
        }
    }
    free(dist); free(in);
}

void ui_pad_art(HDC dc, int cx, int cy, int half, int style, int model, const char *lit)
{
    char b[16];
    snprintf(b, sizeof b, "%s", lit ? lit : "");
    if (b[0] && !b[1]) {                                                   /* a face button, by its place */
        int f = b[0] == 'A' ? 0 : b[0] == 'B' ? 1 : b[0] == 'X' ? 2 : 3;
        if ((ui_face_swap & 1) && f < 2) f ^= 1;
        if ((ui_face_swap & 2) && f >= 2) f = 5 - f;
        b[0] = "ABXY"[f];
    }
    art_draw(dc, style == PR_PS4 ? ART_PS4 : style == PR_PS5 ? ART_PS5 : style == PR_NINTENDO ? (model ? ART_JOYCON : ART_PRO) : style == PR_RETRO ? ART_RETRO : model ? ART_X360 : ART_XONE, cx, cy, half, b);
}

/* The keyboard, the chosen key lit. vk: its Windows code, 0 none */
void ui_keys_art(HDC dc, int cx, int cy, int half, int vk)
{
    char b[16] = "";
    if (vk == VK_SHIFT) vk = VK_LSHIFT;
    if (vk == VK_CONTROL) vk = VK_LCONTROL;
    if (vk) snprintf(b, sizeof b, "k%d", vk);
    art_draw(dc, ART_KEYS, cx, cy, half, b);
}
