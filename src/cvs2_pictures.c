/* The game's own picture copy (USA 0x24430), native.
 *
 * It makes a texture out of a loaded picture one pixel at a time: read a pixel, turn it into 8-bit channels, turn those
 * into the other format, write it, with four calls a pixel. Translated that was most of the 100-300 ms the picture stands
 * still for at each change of scene. The result here is the same to the bit, rounding included (a 5-bit channel does lose
 * its last step on the way through 8 bits; so it does on the console): each channel's way through is worked out once per
 * picture as a table. Formats the game has not been seen to use are left to its own routine.
 *   CVS2_PICTURES=0       the game's routine only
 *   CVS2_PICTURES=check   both, compared byte by byte; [PICTURES] lines say what was copied and any difference */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
extern ptrdiff_t g_xbox_mem_offset;
#define P(a) ((uint8_t *)((uintptr_t)(uint32_t)(a) + g_xbox_mem_offset))
#define W32(a) (*(uint32_t *)P(a))
/* a picture: 0 flags (4: indexed), 4 width, 8 height, C bytes per row, 10 data, 14 bytes per pixel, then for red, green,
 * blue and alpha three words each: bits, shift, mask */
typedef struct { uint32_t flags; int32_t w, h; uint32_t pitch, data, bpp; struct { uint32_t bits, shift, mask; } c[4]; } Pic;

static uint32_t get(const uint8_t *p, uint32_t n) { return n == 4 ? *(const uint32_t *)p : n == 2 ? *(const uint16_t *)p : p[0] | p[1] << 8 | (uint32_t)p[2] << 16; }
static void put(uint8_t *p, uint32_t n, uint32_t v) { if (n == 4) *(uint32_t *)p = v; else if (n == 2) *(uint16_t *)p = (uint16_t)v; else { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); } }

static int copy(const Pic *d, const Pic *s)
{
    static uint32_t t[4][256];                       /* only the game's main thread comes here */
    uint32_t none = 0, k, v;
    int32_t x, y;
    if (d->w <= 0 || d->h <= 0) return 1;
    if (d->w > 4096 || d->h > 4096) return 0;
    if ((d->flags | s->flags) & 4) {                 /* colour numbers: copied as they are */
        if (!(d->flags & s->flags & 4) || d->bpp != 1 || s->bpp != 1) return 0;
        for (y = 0; y < d->h; y++) {
            uint8_t *q = P(d->data + d->pitch * y); const uint8_t *p = P(s->data + s->pitch * y);
            for (x = 0; x < d->w; x++) q[x] = y < s->h && x < s->w ? p[x] : 0;
        }
        return 1;
    }
    if (d->bpp < 2 || d->bpp > 4 || s->bpp < 2 || s->bpp > 4) return 0;
    for (k = 0; k < 4; k++) {
        if (s->c[k].mask > 255 || d->c[k].mask > 255 || (s->c[k].bits && !s->c[k].mask)) return 0;
        for (v = 0; v < 256; v++) {
            uint32_t c = s->c[k].bits ? (v <= s->c[k].mask ? v * 255 / s->c[k].mask : 0) : k == 3 ? 255 : 0;
            t[k][v] = (c * d->c[k].mask / 255) << (d->c[k].shift & 31);
        }
    }
    for (y = 0; y < d->h; y++) {
        uint8_t *q = P(d->data + d->pitch * y); const uint8_t *p = P(s->data + s->pitch * y);
        for (x = 0; x < d->w; x++, q += d->bpp, p += s->bpp) {
            if (y >= s->h || x >= s->w) { put(q, d->bpp, none); continue; }
            v = get(p, s->bpp);
            put(q, d->bpp, t[0][v >> (s->c[0].shift & 31) & s->c[0].mask] | t[1][v >> (s->c[1].shift & 31) & s->c[1].mask]
                         | t[2][v >> (s->c[2].shift & 31) & s->c[2].mask] | t[3][v >> (s->c[3].shift & 31) & s->c[3].mask]);
        }
    }
    return 1;
}

/* patch_gen.py calls this in the routine's place, with the routine itself for what is left to it. 1: done. */
int cvs2_copy_picture(uint32_t dst, uint32_t src, void (*original)(void))
{
    static int mode = -1; static unsigned long n, left, wrong; static double tn, to;
    Pic d, s; uint8_t *was, *his; size_t size; LARGE_INTEGER a, b, c, e, f; int done;
    if (mode < 0) { const char *v = getenv("CVS2_PICTURES"); mode = v && v[0] == '0' ? 0 : v && v[0] == 'c' ? 2 : 1; }
    if (!mode) return 0;
    memcpy(&d, P(dst), sizeof d); memcpy(&s, P(src), sizeof s);
    if (mode == 1) return copy(&d, &s);
    size = d.w > 0 && d.h > 0 ? (size_t)d.pitch * d.h : 0;
    if (size > 64u << 20 || !(was = malloc(size + 1))) return 0;
    if (!(his = malloc(size + 1))) { free(was); return 0; }
    memcpy(was, P(d.data), size);
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a); original(); QueryPerformanceCounter(&b);
    memcpy(his, P(d.data), size); memcpy(P(d.data), was, size);
    QueryPerformanceCounter(&c); done = copy(&d, &s); QueryPerformanceCounter(&e);
    n++; to += (double)(b.QuadPart - a.QuadPart) * 1000 / f.QuadPart; tn += (double)(e.QuadPart - c.QuadPart) * 1000 / f.QuadPart;
    if (!done) left++;
    else if (memcmp(his, P(d.data), size)) wrong++;
    fprintf(stderr, "[PICTURES] %ld x %ld, flags %X bpp %u -> %ld x %ld, flags %X bpp %u: %s | so far %lu, left to the game %lu, DIFFERENT %lu, game %.1f ms, native %.1f ms\n",
            (long)s.w, (long)s.h, s.flags, s.bpp, (long)d.w, (long)d.h, d.flags, d.bpp, !done ? "left" : memcmp(his, P(d.data), size) ? "DIFFERENT" : "same", n, left, wrong, to, tn);
    memcpy(P(d.data), his, size); free(was); free(his);
    return 2;                                        /* the routine has run and popped its return address */
}
