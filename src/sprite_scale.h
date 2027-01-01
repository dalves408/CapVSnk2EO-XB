/* sprite_scale.h - how a fighter's pieces lie on the screen, for the sprite filter (gpu_backend.c and port/src/render_gpu.c).
 * Most fighters are drawn 2 to 1 both ways. Guile, Dhalsim, Sakura, Cammy, Morrigan, Dan and Rolento come from art 384 wide: it was stretched
 * to 640 and is drawn 1 to 1 across and 2 to 1 down. Three of the old pixels are five of the stored ones, always 2, 1 and 2 wide, counted from
 * the fighter's own place: the same when turned round. Filtered as they are, those steps stay. So the run's pieces are looked at while they are
 * drawn, and where the steps are is where no colour changes. Dan (touched up by hand) and some fireballs have real detail there: filtered as
 * they are. Measured over every pose: docs/TEXTURES.md. */
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

enum { SF_NONE, SF_DOUBLE, SF_FINE };                   /* not a fighter's piece; 2 x 2; 1 x 2 */
#define SF_H 240u
#define SF_EDGE 12.0f                                   /* so many of the layer's pixels around the run's pieces are worked on, and 4 laid over the picture: no filter looks further than 8 */
#define SF_OLD_W 390u                                   /* the old pixels: 384 on the screen, and the steps' place moves them up to 4/5 * 3 more; 650 of the screen's */
static const uint32_t SF_W[3] = { 0, 320u, 640u };      /* the layer's width */

/* A sheet also holds the fighters' shadows and parts drawn at other sizes, which would lose detail in the layer: they stay on the picture.
 * Some tiles are turned: along an edge either u or v runs. */
static int sf_scale_of(const Nv2aBatch *b)
{
    uint32_t i, j, n = b->count < 6 ? b->count : 6;
    int seen = 0, kind = SF_NONE;
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n; j++) {
            float dx = fabsf(b->vertices[i].x - b->vertices[j].x), dy = fabsf(b->vertices[i].y - b->vertices[j].y);
            float t = fabsf(b->vertices[i].u - b->vertices[j].u) + fabsf(b->vertices[i].v - b->vertices[j].v), d = dx > dy ? dx : dy, r;
            int k;
            if ((dx > 0.6f && dy > 0.6f) || d < 1.0f || t < 0.5f) continue;                 /* a slanted side, or the same point */
            r = d / t;
            if (dx > dy) {
                k = r >= 1.96f && r <= 2.04f ? SF_DOUBLE : r >= 0.98f && r <= 1.02f ? SF_FINE : SF_NONE;
                if (!k || (kind && kind != k)) return SF_NONE;
                kind = k; seen |= 1;
            } else { if (r < 1.96f || r > 2.04f) return SF_NONE; seen |= 2; }
        }
    return seen == 3 ? kind : SF_NONE;
}
/* Where between two layer pixels a sprite begins: a part of `step` of the picture's pixels (2 or 1). */
static float sf_part(float v, float step) { return v - step * floorf(v / step); }

/* The part of the layer a run covers, 0 to 1 both ways: left, top, right, bottom. The filters' work is done only there, for a run is often small. */
static void sf_box_new(float *o) { o[0] = o[1] = 1; o[2] = o[3] = 0; }
static void sf_box_add(float *o, const Nv2aBatch *b, float px, float py)
{
    uint32_t i;
    for (i = 0; i < b->count; i++) {
        float x = (b->vertices[i].x - px) / 640.0f, y = (b->vertices[i].y - py) / 480.0f;
        x = x < 0 ? 0 : x > 1 ? 1 : x; y = y < 0 ? 0 : y > 1 ? 1 : y;
        if (x < o[0]) o[0] = x;
        if (x > o[2]) o[2] = x;
        if (y < o[1]) o[1] = y;
        if (y > o[3]) o[3] = y;
    }
}

typedef struct { uint32_t change[5], all[5], n; } SfSteps;
/* Counts where the colour changes along the rows of a fine piece, by the screen's column. 128 x 128, 8 bits, swizzled: 7 bits each way. */
static void sf_look(SfSteps *s, const Nv2aBatch *b, const uint8_t *mem)
{
    static uint16_t spread[128];
    const uint8_t *px = mem + b->texture->offset;
    uint32_t i, k;
    if (!spread[1]) for (i = 127; i < 128; i--) { uint32_t o = 0; for (k = 0; k < 7; k++) o |= (i >> k & 1u) << (2 * k); spread[i] = (uint16_t)o; }
    for (i = 0; i + 2 < b->count && s->n < 6000; i += 3) {
        const Nv2aVertex *v = &b->vertices[i], *h0 = NULL, *h1 = NULL, *w0 = NULL, *w1 = NULL;
        float x0, x1, y0, y1, ux, vx, uy, vy, y;
        for (k = 0; k < 3; k++) {                       /* the edge across, and the one down */
            const Nv2aVertex *p = &v[k], *q = &v[(k + 1) % 3];
            float dx = fabsf(p->x - q->x), dy = fabsf(p->y - q->y);
            if (dx > 1 && dy < 0.6f) { h0 = p; h1 = q; } else if (dy > 1 && dx < 0.6f) { w0 = p; w1 = q; }
        }
        if (!h0 || !w0) continue;
        ux = (h1->u - h0->u) / (h1->x - h0->x); vx = (h1->v - h0->v) / (h1->x - h0->x);
        uy = (w1->u - w0->u) / (w1->y - w0->y); vy = (w1->v - w0->v) / (w1->y - w0->y);
        x0 = fminf(h0->x, h1->x); x1 = fmaxf(h0->x, h1->x); y0 = fminf(w0->y, w1->y); y1 = fmaxf(w0->y, w1->y);
        if (x1 - x0 > 130 || y1 - y0 > 260) continue;
        for (y = y0 + 1; y < y1; y += 4) {              /* every other row will do */
            float u = h0->u + (x0 + 0.5f - h0->x) * ux + (y - h0->y) * uy, w = h0->v + (x0 + 0.5f - h0->x) * vx + (y - h0->y) * vy;
            int c = (int)floorf(x0 + 0.01f), n = (int)(x1 - x0 + 0.5f), was = 0, m = ((c % 5) + 5) % 5;
            for (; n > 0; n--, u += ux, w += vx) {
                int now = px[spread[(int)u & 127] | spread[(int)w & 127] << 1];
                if (was & 15 && now & 15) { s->all[m]++; s->change[m] += now != was; s->n++; }
                was = now; if (++m == 5) m = 0;
            }
        }
    }
}
/* all[m], change[m]: between the column before and column m (of five). The old pixels begin at p, p + 2 and p + 3: none begins at p + 1 and p + 4.
 * Returns 0 to -4, the column where a group of five begins at the left edge, or 1: no steps (real detail, or too little to tell). */
static int sf_steps(const SfSteps *s)
{
    float q[5], mean = 0, best = 1e9f; int p, at = 0;
    if (s->n < 150) return 1;
    for (p = 0; p < 5; p++) { if (s->all[p] < 12) return 1; q[p] = (float)s->change[p] / (float)s->all[p]; mean += q[p] / 5; }
    if (mean < 0.02f) return 1;
    for (p = 0; p < 5; p++) { float v = (q[(p + 1) % 5] + q[(p + 4) % 5]) / 2 / mean; if (v < best) { best = v; at = p; } }
    return best > 0.4f ? 1 : at ? at - 5 : 0;
}
