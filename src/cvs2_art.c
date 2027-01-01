/* cvs2_art.c - the fighters' portraits for the room's screens, read from the player's own game files when they are first shown.
 *
 * ps2\afs02.afs holds 518 files; 17 + the fighter's number is that fighter's faces: a table of four offsets, each a TIM2 picture
 * packed with the game's own LZ of 16-bit words. The second is the painting of the select screen, 256 x 256 in 256 colours. (The
 * layout is as cvs2-decomp's docs/assets.md describes it.) Every read is checked: a broken file gives no picture, never a crash. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cvs2_ui.h"
#define SIDE   256
#define NCHAR  48
#define OUTMAX 0x20000u
static struct { uint32_t *px; int tried, head; } s_face[NCHAR];      /* premultiplied; head: the middle of the head, across */
static CRITICAL_SECTION s_cs; static INIT_ONCE s_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK once(PINIT_ONCE o, PVOID p, PVOID *c) { (void)o; (void)p; (void)c; InitializeCriticalSection(&s_cs); return TRUE; }
static uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t u16(const uint8_t *p) { return p[0] | p[1] << 8; }

static FILE *archive(void)
{
    static const char *const AT[] = { "%s\\ps2\\afs02.afs", "%s\\game_files\\ps2\\afs02.afs", "%s\\game\\ps2\\afs02.afs" };
    char dir[MAX_PATH], n[MAX_PATH + 32], *e; const char *g = getenv("CVS2_GAME_DIR"); FILE *f;
    if (g && *g) { snprintf(n, sizeof n, AT[0], g); return fopen(n, "rb"); }
#ifdef __ANDROID__
    { extern const char *port_storage_big(void); if (port_storage_big()[0]) { snprintf(n, sizeof n, AT[1], port_storage_big()); return fopen(n, "rb"); } }     /* on the SD card */
#endif
    GetModuleFileNameA(NULL, dir, sizeof dir); if ((e = strrchr(dir, '\\')) != NULL) *e = 0;
    snprintf(n, sizeof n, AT[1], dir); f = fopen(n, "rb");
    if (!f) { snprintf(n, sizeof n, AT[2], dir); f = fopen(n, "rb"); }
    return f;
}
/* A flag word gives 16 bits, the highest first: 0, a word as it is; 1, a token: how far back (11 bits) and how many words (5 bits, 0:
 * in the next word). Nothing back: that many zeros, or the end. */
static size_t unpack(const uint8_t *s, size_t n, uint16_t *out, size_t cap)
{
    size_t i = 0, o = 0; uint32_t flags = 0, bit = 0;
#define NEXT(v) do { if (i + 2 > n) return 0; (v) = u16(s + i); i += 2; } while (0)
    for (;; bit >>= 1) {
        uint32_t t, back, c;
        if (!bit) { NEXT(flags); bit = 0x8000; }
        NEXT(t);
        if (!(flags & bit)) { if (o >= cap) return 0; out[o++] = (uint16_t)t; continue; }
        back = t & 0x7FF; c = t >> 11;
        if (!c) NEXT(c);
        if (!back && !c) return o * 2;
        if (back > o || c > cap - o) return 0;
        for (; c; c--, o++) out[o] = back ? out[o - back] : 0;
    }
#undef NEXT
}
static uint32_t *load(int id, int *head)
{
    FILE *f = archive(); uint8_t h[16], *b = NULL, *t = NULL; uint32_t at, size, off, *px = NULL, img, cl, hdr; size_t n; int x, y, top = -1; long long sum = 0, cnt = 0;
    if (!f) return NULL;
    if (fread(h, 1, 8, f) != 8 || memcmp(h, "AFS", 4) || u32(h + 4) < 17 + NCHAR || fseek(f, 8 + 8 * (17 + id), SEEK_SET) || fread(h, 1, 8, f) != 8) goto out;
    at = u32(h); size = u32(h + 4);
    if (size < 16 || size > 0x100000 || !(b = malloc(size)) || !(t = malloc(OUTMAX)) || fseek(f, (long)at, SEEK_SET) || fread(b, 1, size, f) != size) goto out;
    off = u32(b + 4);
    if (u32(b) != 16 || off >= size) goto out;
    n = unpack(b + off, size - off, (uint16_t *)t, OUTMAX / 2);
    hdr = t[5] == 1 ? 0x80 : 0x10;
    if (n < hdr + 0x30 || memcmp(t, "TIM2", 4)) goto out;
    img = hdr + u16(t + hdr + 12); cl = img + u32(t + hdr + 8);
    if (t[hdr + 19] != 5 || u16(t + hdr + 20) != SIDE || u16(t + hdr + 22) != SIDE || u16(t + hdr + 14) != 256 || u32(t + hdr + 8) < SIDE * SIDE
        || u32(t + hdr + 8) > n || (size_t)cl + 1024 > n || !(px = malloc(SIDE * SIDE * 4))) goto out;
    for (y = 0; y < SIDE; y++) for (x = 0; x < SIDE; x++) {
        uint32_t i = t[img + y * SIDE + x], a; const uint8_t *c;
        i = (i & ~0x18u) | (i & 8) << 1 | (i & 16) >> 1;               /* the console's order of the colours */
        c = t + cl + i * 4; a = c[3] >= 128 ? 255 : c[3] * 2u;
        px[y * SIDE + x] = a << 24 | (c[0] * a / 255) << 16 | (c[1] * a / 255) << 8 | c[2] * a / 255;
        if (a > 128) { if (top < 0) top = y; if (y < top + 70) { sum += x; cnt++; } }
    }
    *head = cnt ? (int)(sum / cnt) : SIDE / 2;
out:
    free(b); free(t); fclose(f);
    return px;
}
static const uint32_t *face(int id, int *head)
{
    const uint32_t *p;
    if (id < 0 || id >= NCHAR) return NULL;
    InitOnceExecuteOnce(&s_once, once, NULL, NULL);
    EnterCriticalSection(&s_cs);
    if (!s_face[id].tried) { s_face[id].tried = 1; s_face[id].px = load(id, &s_face[id].head); }
    p = s_face[id].px; *head = s_face[id].head;
    LeaveCriticalSection(&s_cs);
    return p;
}
int cvs2_art_ready(void) { int h; return face(0, &h) != NULL; }

/* A fighter's portrait fills r, on an ember glow: all of its height, and as much of its width as r's shape has room for, round the
 * head. dim > 0 darkens it (to 255). 0 if there is none. */
int cvs2_art_portrait(HDC dc, int id, const RECT *r, int dim)
{
    int w = r->right - r->left, h = r->bottom - r->top, x, y, head; double cw, ch, x0; const uint32_t *s = face(id, &head);
    HDC m; HBITMAP bm; HGDIOBJ ob; BITMAPINFO bi; void *bits = NULL; uint32_t *d;
    if (!s || w <= 0 || h <= 0 || w > 2048 || h > 2048) return 0;
    cw = SIDE; ch = SIDE;
    if (w < h) cw = SIDE * (double)w / h; else ch = SIDE * (double)h / w;
    x0 = head - cw / 2; if (x0 < 0) x0 = 0; if (x0 > SIDE - cw) x0 = SIDE - cw;
    memset(&bi, 0, sizeof bi); bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    if (!(m = CreateCompatibleDC(dc))) return 0;
    if (!(bm = CreateDIBSection(m, &bi, DIB_RGB_COLORS, &bits, NULL, 0)) || !bits) { DeleteDC(m); return 0; }
    d = bits; ob = SelectObject(m, bm); GdiFlush();
    for (y = 0; y < h; y++) {
        double ya = ch * y / h, yb = ch * (y + 1) / h; int g = 255 * y / h;
        for (x = 0; x < w; x++) {
            double xa = x0 + cw * x / w, xb = x0 + cw * (x + 1) / w, c[4] = { 0, 0, 0, 0 }, all = 0; int i, j, k; uint32_t v = 0;
            int back[3] = { 20 + 14 * g / 255, 22 + 30 * g / 255, 34 + 96 * g / 255 };          /* blue, green, red */
            for (j = (int)ya; j < SIDE && j < yb; j++) for (i = (int)xa; i < SIDE && i < xb; i++) {      /* every point under this one, by how much */
                double u = min(xb, i + 1) - max(xa, i), q = min(yb, j + 1) - max(ya, j), a = u * q; uint32_t p = s[j * SIDE + i];
                for (k = 0; k < 4; k++) c[k] += a * (p >> 8 * k & 255);
                all += a;
            }
            if (all <= 0) all = 1;
            for (k = 0; k < 3; k++) {
                int o = (int)(c[k] / all + back[k] * (1 - c[3] / all / 255) + 0.5);
                o = o * (255 - (dim < 0 ? 0 : dim > 255 ? 255 : dim)) / 255; v |= (uint32_t)(o > 255 ? 255 : o) << 8 * k;
            }
            d[y * w + x] = 0xFF000000u | v;
        }
    }
    BitBlt(dc, r->left, r->top, w, h, m, 0, 0, SRCCOPY);
    SelectObject(m, ob); DeleteObject(bm); DeleteDC(m);
    return 1;
}
