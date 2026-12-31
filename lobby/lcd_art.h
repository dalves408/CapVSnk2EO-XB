/* lcd_art.h - the CvS2 look for the Pi's 240x240 LCD HAT: the same scorched stone, lava cracks, flame, slanted plates, molten
 * letters and Clash diamond as the game's own windows (src/cvs2_ui.c), for lcd_draw.h's picture. Included by lcd_cvs2.c. */
static float a_sat(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float a_step(float a, float b, float v) { v = a_sat((v - a) / (b - a)); return v * v * (3 - 2 * v); }
static uint32_t a_mix(uint32_t a, uint32_t b, float t)
{
    int k; uint32_t o = 0;
    for (k = 0; k < 24; k += 8) { float x = (float)(a >> k & 255), y = (float)(b >> k & 255); o |= (uint32_t)(x + (y - x) * a_sat(t) + 0.5f) << k; }
    return o;
}
static void a_put(int x, int y, uint32_t c, float a) { if (a > 0) put(x, y, c, (int)(a_sat(a) * 255 + 0.5f)); }

/* ---- the stone ---- */
static float a_hash(int x, int y, int k)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)k * 2246822519u;
    h = (h ^ h >> 13) * 1274126177u;
    return (float)((h ^ h >> 16) & 0xFFFFFF) / 16777216.0f;
}
static float a_noise(float x, float y, int k)
{
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = x - ix, fy = y - iy, a, b;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    a = a_hash(ix, iy, k) + (a_hash(ix + 1, iy, k) - a_hash(ix, iy, k)) * fx;
    b = a_hash(ix, iy + 1, k) + (a_hash(ix + 1, iy + 1, k) - a_hash(ix, iy + 1, k)) * fx;
    return a + (b - a) * fy;
}
static float a_fbm(float x, float y, int k)
{
    return a_noise(x, y, k) * 0.52f + a_noise(x * 2.1f, y * 2.1f, k + 1) * 0.27f + a_noise(x * 4.3f, y * 4.3f, k + 2) * 0.14f + a_noise(x * 8.7f, y * 8.7f, k + 3) * 0.07f;
}
static float a_cracks(float x, float y)             /* 0 in a crack: how far to the border between the two nearest stones */
{
    int ix = (int)floorf(x), iy = (int)floorf(y), i, j;
    float d1 = 9, d2 = 9;
    for (j = -1; j <= 1; j++)
        for (i = -1; i <= 1; i++) {
            float px = ix + i + a_hash(ix + i, iy + j, 50) - x, py = iy + j + a_hash(ix + i, iy + j, 51) - y, d = px * px + py * py;
            if (d < d1) { d2 = d1; d1 = d; } else if (d < d2) d2 = d;
        }
    return sqrtf(d2) - sqrtf(d1);
}
/* the page: stone with a crescent of flame round its lower right, embers in the cracks near it. Darker than the game's: small letters
 * stand on it. The panel has 5 or 6 bits a colour, so the shades are dithered. */
static uint16_t s_bg[W * H];
static void bg_make(void)
{
    static int made;
    static const uint8_t B[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    int px, py;
    if (made) return;
    made = 1;
    for (py = 0; py < H; py++)
        for (px = 0; px < W; px++) {
            float x = (px + 0.5f) / H, y = (py + 0.5f) / H, wx = a_fbm(x * 5, y * 5, 7) - 0.5f, wy = a_fbm(x * 5, y * 5, 17) - 0.5f;
            float st = 0.12f + 0.20f * a_fbm(x * 9, y * 9, 1) + 0.04f * a_noise(x * 90, y * 90, 5), cr = a_cracks(x * 4.2f + wx * 1.3f, y * 4.2f + wy * 1.3f);
            float dx = x - 0.52f, dy = y - 0.46f, d = sqrtf(dx * dx + dy * dy) + wx * 0.05f, ang = atan2f(dy, dx);
            float ex = dx - 0.085f, ey = dy + 0.10f, in = sqrtf(ex * ex + ey * ey) + wy * 0.06f;
            float body = a_step(0.70f, 0.62f, d) * a_step(0.52f, 0.60f, in), str = a_fbm(ang * 3.2f, d * 26, 30), heat = body * (0.40f + 0.75f * str);
            float glow = a_step(0.36f, 0.0f, fabsf(d - 0.62f)) * 0.30f * a_step(0.26f, 0.62f, in), r, g, b, e, q;
            st *= 0.35f + 0.65f * a_step(0.0f, 0.09f, cr);
            st *= 1.0f - 0.35f * a_step(0.45f, 1.0f, fabsf(x - 0.5f) + fabsf(y - 0.5f));
            r = st * 1.06f + glow * 0.62f; g = st * 0.98f + glow * 0.18f; b = st * 0.96f + glow * 0.03f;
            e = a_step(0.055f, 0.0f, cr) * (glow + 0.05f) * 2.6f; r += e; g += e * 0.36f; b += e * 0.05f;
            if (heat > 0) {
                float k = a_sat(heat), a = a_step(0.0f, 0.35f, heat);
                r += (0.72f + 0.30f * k - r) * a; g += (0.10f + 0.72f * k * k - g) * a; b += (0.02f + 0.26f * k * k * k * k - b) * a;
            }
            q = (B[(py & 3) * 4 + (px & 3)] - 7.5f) / 16.0f; r *= 0.80f; g *= 0.80f; b *= 0.80f;
            s_bg[py * W + px] = rgb((uint32_t)((int)(a_sat(r + q / 31) * 255) << 16 | (int)(a_sat(g + q / 63) * 255) << 8 | (int)(a_sat(b + q / 31) * 255)));
        }
}

/* ---- plates: slanted ends, as the game's rows ---- */
static void plate(int x0, int y0, int x1, int y1, uint32_t c0, uint32_t c1, float alpha, uint32_t edge)
{
    float h = (float)(y1 - y0), sl = h * 0.32f;
    int x, y;
    for (y = y0; y < y1; y++) {
        float t = (y - y0 + 0.5f) / h, l = x0 + sl * (1 - t), r = x1 - sl * t;
        uint32_t c = a_mix(c0, c1, t);
        for (x = (int)l; x <= (int)r; x++) {
            float a = a_sat(fminf(x + 1 - l, r - x)), in = fminf(fminf((float)(y - y0), (float)(y1 - 1 - y)), fminf(x - l, r - 1 - x));
            a_put(x, y, c, a * alpha);
            if (edge && in < 1) a_put(x, y, edge, a);
        }
    }
}
#define FLAME0 0xFFC040
#define FLAME1 0xD23C06
static void plate_dark(int x0, int y0, int x1, int y1) { plate(x0, y0, x1, y1, 0x2A1E1A, 0x0E0A09, 0.86f, 0x6E5A4A); }
static void plate_hot(int x0, int y0, int x1, int y1) { plate(x0, y0, x1, y1, 0xE8660E, 0x8E1E04, 0.96f, FLAME0); }
/* the page darker here, for a lot of small letters */
static void shade(int x0, int y0, int x1, int y1)
{
    int x, y;
    for (y = y0; y < y1; y++) for (x = x0; x < x1; x++) { int e = x == x0 || x == x1 - 1 || y == y0 || y == y1 - 1; a_put(x, y, e ? 0x6E5A4A : 0x0C0807, e ? 0.9f : 0.74f); }
}
/* a line of flame, hot in its middle */
static void flame_line(int x0, int x1, int y, int thick)
{
    int x, k;
    for (x = x0; x < x1; x++) {
        float t = (x - x0) / (float)(x1 - x0), m = 1 - fabsf(t * 2 - 1);
        for (k = 0; k < thick; k++) a_put(x, y + k, a_mix(0xB42A04, 0xFFD668, m), 1);
        a_put(x, y - 1, 0xFF6A12, 0.35f * m); a_put(x, y + thick, 0xFF6A12, 0.45f * m); a_put(x, y + thick + 1, 0xFF6A12, 0.2f * m);
    }
}

/* ---- molten letters: leaning, dark round them, light at the top to deep orange at the waist and bright again below ---- */
static float molten_w(const char *s, float px) { return text_w(s, px) + px * 0.16f; }
static void molten(float x, int top, const char *s, float px, int o)
{
    float lean = 0.18f, waist = top + px * 0.62f, a0 = top + px * 0.22f, a1 = top + px * 0.95f;
    int bx0 = (int)x - o - 2, by0 = top - o, bx1 = (int)(x + molten_w(s, px)) + o + 4, by1 = top + (int)(px * 1.3f) + o, X, Y, i, j;
    static uint8_t m[W * H];
    if (bx0 < 0) bx0 = 0;
    if (by0 < 0) by0 = 0;
    if (bx1 > W) bx1 = W;
    if (by1 > H) by1 = H;
    if (bx1 <= bx0 || by1 <= by0) return;
    for (Y = by0; Y < by1; Y++) memset(&s_mask[Y * W + bx0], 0, (size_t)(bx1 - bx0));
    s_to_mask = 1; text(x, top, s, px, 0); s_to_mask = 0;
    for (Y = by0; Y < by1; Y++)
        for (X = bx0; X < bx1; X++) {                 /* leaned to the right about its foot */
            float sx = X - (a1 - Y) * lean, f; int k = (int)floorf(sx); f = sx - k;
            i = k >= bx0 && k < bx1 ? s_mask[Y * W + k] : 0; j = k + 1 >= bx0 && k + 1 < bx1 ? s_mask[Y * W + k + 1] : 0;
            m[Y * W + X] = (uint8_t)(i + (j - i) * f);
        }
    for (Y = by0; Y < by1; Y++)
        for (X = bx0; X < bx1; X++) {
            int w = 0;
            for (j = -o; j <= o; j++) for (i = -o; i <= o; i++) if (X + i >= bx0 && X + i < bx1 && Y + j >= by0 && Y + j < by1 && m[(Y + j) * W + X + i] > w) w = m[(Y + j) * W + X + i];
            if (w) put(X, Y, 0x160704, w);
        }
    for (Y = by0; Y < by1; Y++) {
        uint32_t c = Y < waist ? a_mix(0xFFFAD6, 0xFFBA30, (Y - a0) / (waist - a0)) : a_mix(0xE8560A, 0xFFB43C, (Y - waist) / (a1 - waist));
        for (X = bx0; X < bx1; X++) if (m[Y * W + X]) put(X, Y, c, m[Y * W + X]);
    }
}
static void molten_fit(int x, int top, int maxw, const char *s, float px, int o)      /* a little smaller first, then cut */
{
    char b[80]; float p = px;
    while (p > px * 0.72f && molten_w(s, p) > maxw) p -= 0.5f;
    fit(b, sizeof b, s, (int)(maxw - p * 0.16f), p);
    molten((float)x, top + (int)((px - p) * 0.6f), b, p, o);
}
static void molten_mid(int cx, int top, int maxw, const char *s, float px, int o)
{
    float w = molten_w(s, px); if (w > maxw) w = (float)maxw;
    molten_fit((int)(cx - w / 2), top, maxw, s, px, o);
}
/* small letters stand out on the stone with a dark edge */
static void text_e(float x, int top, const char *s, float px, uint32_t c)
{
    static const signed char D[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
    int i;
    for (i = 0; i < 4; i++) text(x + D[i][0], top + D[i][1], s, px, 0x0A0605);
    text(x, top, s, px, c);
}

/* ---- the port's sign, the Clash diamond (resources/cvs2_icon.svg), as ui_emblem: red and blue, split where the two sides meet ---- */
static float a_split(float y)
{
    static const float P[7][2] = { { -0.86f, 0.07f }, { -0.61f, 0.12f }, { -0.32f, -0.05f }, { -0.02f, 0.16f }, { 0.25f, -0.06f }, { 0.56f, 0.12f }, { 0.84f, 0.07f } };
    int i;
    if (y <= P[0][0]) return P[0][1];
    for (i = 0; i < 6; i++) if (y < P[i + 1][0]) return P[i][1] + (P[i + 1][1] - P[i][1]) * (y - P[i][0]) / (P[i + 1][0] - P[i][0]);
    return P[6][1];
}
static void emblem(int cx, int cy, int rad, float flare)
{
    int x, y;
    for (y = cy - rad * 2; y < cy + rad * 2; y++) {
        float dy = (y - cy + 0.5f) / rad / 1.08f, c = a_split(dy);
        for (x = cx - rad * 2; x < cx + rad * 2; x++) {
            float dx = (x - cx + 0.5f) / rad / 1.08f, r = sqrtf(dx * dx + dy * dy), d = fabsf(dx) + fabsf(dy), aa = 1.6f / rad, off = fabsf(dx - c), ray, in, t;
            if (r > 1.8f) continue;
            a_put(x, y, 0xFF8410, 0.40f * flare * a_step(1.8f, 0.7f, r));
            a_put(x, y, 0x0E0908, a_step(1.0f + aa, 1.0f, d));
            in = a_step(0.93f + aa, 0.93f, d); t = a_sat(dy * 0.5f + 0.5f);
            a_put(x, y, dx < c ? a_mix(0xFF5A3A, 0x8D0A08, t) : a_mix(0x4AA3FF, 0x0C2183, t), in);
            a_put(x, y, dx < c ? 0xFFB199 : 0xB6DCFF, 0.8f * in * a_step(0.87f - aa, 0.87f, d));
            a_put(x, y, 0xFFB23C, 0.85f * in * a_step(0.20f, 0.05f, off));
            a_put(x, y, 0xFFF3B0, in * a_step(0.055f + aa, 0.055f, off));
            ray = powf(fabsf(cosf((atan2f(dy, dx) + 0.19f) * 4)), 7);
            a_put(x, y, 0xFFECBE, 0.8f * flare * a_step(0.55f, 0.10f, r));
            a_put(x, y, 0xFFFFFF, a_step((0.15f + 0.40f * ray) * flare + aa, (0.15f + 0.40f * ray) * flare - 0.04f, r));
        }
    }
}

/* embers rising over the page; t in ms */
static void embers(long t, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        float life = 2600 + 2400 * a_hash(i, 1, 90), at = fmodf(t + life * a_hash(i, 2, 91), life) / life; int turn = (int)((t + life * a_hash(i, 2, 91)) / life);
        float x = W * a_hash(i, turn & 1023, 92) + 9 * sinf(at * 6 + i), y = H - 18 - (H - 50) * at, a = (1 - at) * a_step(0, 0.1f, at), r = 0.7f + 1.1f * a_hash(i, turn & 1023, 93) * (1 - at);
        int X, Y;
        for (Y = (int)(y - r - 2); Y <= (int)(y + r + 2); Y++)
            for (X = (int)(x - r - 2); X <= (int)(x + r + 2); X++) {
                float d = hypotf(X + 0.5f - x, Y + 0.5f - y);
                if (Y > 34) { a_put(X, Y, 0xFF5A08, a * 0.45f * a_step(r + 2, r * 0.5f, d)); a_put(X, Y, a_mix(0xFF8A20, 0xFFE890, a), a * a_step(r + 0.5f, r - 0.5f, d)); }
            }
    }
}
/* a gauge of lava in a dark channel */
static void bar(int x, int y, int w, int h, double pct, uint32_t on)
{
    float f = (float)((w - 4) * (pct < 0 ? 0 : pct > 100 ? 100 : pct) / 100.0); int i, j;
    plate(x, y, x + w, y + h, 0x0A0706, 0x1C1411, 0.95f, 0x6E5A4A);
    for (j = 2; j < h - 2; j++)
        for (i = 0; i < (int)f; i++) {
            float t = (j - 1.5f) / (h - 4), l = 2 + h * 0.32f * (1 - (j + 0.5f) / h);
            uint32_t c = on ? on : a_mix(0xE04A08, 0xFFD050, i / (float)(w - 4));
            a_put(x + (int)l + i, y + j, a_mix(a_mix(c, 0xFFFFFF, 0.35f), a_mix(c, 0, 0.35f), t), i + l + h * 0.32f < w ? 1 : 0);
        }
}
