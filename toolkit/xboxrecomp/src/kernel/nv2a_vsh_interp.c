/**
 * NV2A vertex program interpreter. See nv2a_vsh_interp.h for why it exists.
 *
 * Encoding. An instruction is four dwords; dword 0 is unused. Fields, as
 * (dword, lowest bit, width):
 *
 *   ILU op        1 25 3      MAC op        1 21 4
 *   const index   1 13 8      input index   1  9 4   (shared by A, B, C)
 *   A negate      1  8 1      A swizzle     1  0 8   (x y z w, 2 bits each,
 *   A temp        2 28 4      A mux         2 26 2    x highest)
 *   B negate      2 25 1      B swizzle     2 17 8
 *   B temp        2 13 4      B mux         2 11 2
 *   C negate      2 10 1      C swizzle     2  2 8
 *   C temp        2 0 2 (high) : 3 30 2 (low)          C mux 3 28 2
 *   MAC temp mask 3 24 4      temp dest     3 20 4
 *   ILU temp mask 3 16 4      out mask      3 12 4
 *   out to o[]    3 11 1      out address   3  3 8   (0: to c[])
 *   out from ILU  3  2 1      a0.x relative 3  1 1   final 3 0 1
 *
 * Masks are x=8 y=4 z=2 w=1. A source mux of 1 reads a temp, 2 an input,
 * 3 a constant. Temp 12 is oPos. When an instruction carries both a MAC and
 * an ILU op, the ILU's temp write goes to R1 whatever the temp field says,
 * and both units read their sources before either writes.
 *
 * The layout is checked against real programs rather than taken on trust:
 * RECOMP_VSH_DUMP disassembles each program the title uploads, and an Xbox
 * D3D program is recognisable -- DP4s against the matrix constants, ending in
 * the runtime's screen-space epilogue (RCC of R12.w, then a MAD into oPos).
 */
#include "nv2a_vsh_interp.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t s_program[NV2A_VSH_SLOTS][4];
static float    s_const[NV2A_VSH_CONSTANTS][4];
static uint32_t s_load_slot, s_load_word, s_start_slot;
/* Bumped on every program write, so the decoded copy (nv2a_vsh_run) knows when it is stale. */
static uint32_t s_prog_gen = 1;
/* Bumped on every constant write, for the constants the batch path keeps ready (nv2a_vsh_batch_begin). */
static uint32_t s_const_gen = 1;
static uint32_t s_const_load, s_const_word;
static uint32_t s_cxt_write;
static int      s_const_trace = -1;      /* RECOMP_VSH_DUMP: constant traffic */

static int vsh_dump_enabled(void)
{
    if (s_const_trace < 0)
        s_const_trace = getenv("RECOMP_VSH_DUMP") != NULL;
    return s_const_trace;
}

static uint32_t field(const uint32_t *ins, int dw, int lo, int width)
{
    return (ins[dw] >> lo) & ((1u << width) - 1u);
}

/* ---- uploads ------------------------------------------------------------ */

void nv2a_vsh_set_load_slot(uint32_t slot)
{
    s_load_slot = slot;
    s_load_word = 0;
}

void nv2a_vsh_program_word(uint32_t word)
{
    /* D3D sends the whole program again for each letter of a screen of text: only a changed one is decoded again. */
    if (s_load_slot < NV2A_VSH_SLOTS && s_program[s_load_slot][s_load_word] != word) {
        s_program[s_load_slot][s_load_word] = word;
        s_prog_gen++;
    }
    if (++s_load_word == 4) {
        s_load_word = 0;
        s_load_slot++;
    }
}

void nv2a_vsh_set_start_slot(uint32_t slot) { s_start_slot = slot; }
void nv2a_vsh_set_cxt_write(uint32_t enable) { s_cxt_write = enable; }
int nv2a_vsh_keeps_state(void) { return s_cxt_write != 0; }

void nv2a_vsh_set_constant_load(uint32_t index)
{
    s_const_load = index;
    s_const_word = 0;
    if (vsh_dump_enabled())
        fprintf(stderr, "  [VSH] constant load -> c[%u]\n", index);
}

void nv2a_vsh_constant_word(uint32_t word)
{
    s_const_gen++;
    if (s_const_load < NV2A_VSH_CONSTANTS)
        memcpy(&s_const[s_const_load][s_const_word], &word, 4);
    else if (vsh_dump_enabled()) {
        static int warned;
        if (warned++ < 8)
            fprintf(stderr, "  [VSH] constant write DROPPED (c[%u] >= %u)\n",
                    s_const_load, NV2A_VSH_CONSTANTS);
    }
    if (vsh_dump_enabled() && s_const_word == 3 && s_const_load >= 64) {
        static int shown;
        if (shown++ < 96)
            fprintf(stderr, "  [VSH] c[%u] = %.6g %.6g %.6g %.6g\n",
                    s_const_load, s_const[s_const_load][0],
                    s_const[s_const_load][1], s_const[s_const_load][2],
                    s_const[s_const_load][3]);
    }
    if (++s_const_word == 4) {
        s_const_word = 0;
        s_const_load++;
    }
}

void nv2a_vsh_set_constant(uint32_t index, const float v[4])
{
    s_const_gen++;
    if (index < NV2A_VSH_CONSTANTS)
        memcpy(s_const[index], v, sizeof s_const[index]);
}

void nv2a_vsh_set_instruction(uint32_t slot, const uint32_t words[4])
{
    if (slot < NV2A_VSH_SLOTS)
        memcpy(s_program[slot], words, sizeof s_program[slot]);
    s_prog_gen++;
}

/* ---- disassembly (RECOMP_VSH_DUMP) --------------------------------------- */

static const char *const k_mac[16] = {
    "nop", "mov", "mul", "add", "mad", "dp3", "dph", "dp4",
    "dst", "min", "max", "slt", "sge", "arl", "mac14", "mac15"
};
static const char *const k_ilu[8] = {
    "nop", "mov", "rcp", "rcc", "rsq", "exp", "log", "lit"
};

static void dis_src(char *b, size_t n, const uint32_t *ins, int which)
{
    static const char sw[] = "xyzw";
    uint32_t neg, swz, mux, reg;

    if (which == 0) {
        neg = field(ins, 1, 8, 1); swz = field(ins, 1, 0, 8);
        mux = field(ins, 2, 26, 2); reg = field(ins, 2, 28, 4);
    } else if (which == 1) {
        neg = field(ins, 2, 25, 1); swz = field(ins, 2, 17, 8);
        mux = field(ins, 2, 11, 2); reg = field(ins, 2, 13, 4);
    } else {
        neg = field(ins, 2, 10, 1); swz = field(ins, 2, 2, 8);
        mux = field(ins, 3, 28, 2);
        reg = (field(ins, 2, 0, 2) << 2) | field(ins, 3, 30, 2);
    }
    if (mux == 1)
        snprintf(b, n, "%sR%u", neg ? "-" : "", reg);
    else if (mux == 2)
        snprintf(b, n, "%sv%u", neg ? "-" : "", field(ins, 1, 9, 4));
    else
        snprintf(b, n, "%sc[%s%u]", neg ? "-" : "",
                 field(ins, 3, 1, 1) ? "a0.x+" : "", field(ins, 1, 13, 8));
    {
        size_t l = strlen(b);
        if (l + 6 < n)
            snprintf(b + l, n - l, ".%c%c%c%c", sw[(swz >> 6) & 3],
                     sw[(swz >> 4) & 3], sw[(swz >> 2) & 3], sw[swz & 3]);
    }
}

static void dump_program(uint32_t start)
{
    uint32_t s;
    fprintf(stderr, "  [VSH] program at slot %u:\n", start);
    for (s = start; s < NV2A_VSH_SLOTS; s++) {
        const uint32_t *ins = s_program[s];
        char a[40], bb[40], c[40];
        dis_src(a, sizeof a, ins, 0);
        dis_src(bb, sizeof bb, ins, 1);
        dis_src(c, sizeof c, ins, 2);
        fprintf(stderr, "  [VSH] %3u %-4s %-4s A=%s B=%s C=%s  R%u mac%X ilu%X"
                " out%s%u m%X%s%s\n", s,
                k_mac[field(ins, 1, 21, 4)], k_ilu[field(ins, 1, 25, 3)],
                a, bb, c, field(ins, 3, 20, 4), field(ins, 3, 24, 4),
                field(ins, 3, 16, 4), field(ins, 3, 11, 1) ? "o" : "c",
                field(ins, 3, 3, 8), field(ins, 3, 12, 4),
                field(ins, 3, 2, 1) ? " ilu" : " mac",
                field(ins, 3, 0, 1) ? " FINAL" : "");
        if (field(ins, 3, 0, 1))
            break;
    }
    fflush(stderr);
}

const float *nv2a_vsh_constant(uint32_t index)
{
    return s_const[index < NV2A_VSH_CONSTANTS ? index : 0];
}

void nv2a_vsh_constant_component(uint32_t index, uint32_t comp, uint32_t word)
{
    s_const_gen++;
    if (index < NV2A_VSH_CONSTANTS && comp < 4)
        memcpy(&s_const[index][comp], &word, 4);
}

/* ---- execution ----------------------------------------------------------- */

typedef struct { float v[4]; } vec4;

static vec4 read_src(const uint32_t *ins, int which,
                     const float in[NV2A_VSH_INPUTS][4],
                     const vec4 *temp, const vec4 *opos, int a0)
{
    uint32_t neg, swz, mux, reg;
    const float *s;
    vec4 r;

    if (which == 0) {
        neg = field(ins, 1, 8, 1); swz = field(ins, 1, 0, 8);
        mux = field(ins, 2, 26, 2); reg = field(ins, 2, 28, 4);
    } else if (which == 1) {
        neg = field(ins, 2, 25, 1); swz = field(ins, 2, 17, 8);
        mux = field(ins, 2, 11, 2); reg = field(ins, 2, 13, 4);
    } else {
        neg = field(ins, 2, 10, 1); swz = field(ins, 2, 2, 8);
        mux = field(ins, 3, 28, 2);
        reg = (field(ins, 2, 0, 2) << 2) | field(ins, 3, 30, 2);
    }

    if (mux == 1)
        s = (reg == 12) ? opos->v : (reg < 12 ? temp[reg].v : temp[0].v);
    else if (mux == 2)
        s = in[field(ins, 1, 9, 4)];
    else {
        int ci = (int)field(ins, 1, 13, 8);
        if (field(ins, 3, 1, 1))
            ci += a0;
        if (ci < 0 || ci >= NV2A_VSH_CONSTANTS)
            ci = 0;
        s = s_const[ci];
    }
    r.v[0] = s[(swz >> 6) & 3];
    r.v[1] = s[(swz >> 4) & 3];
    r.v[2] = s[(swz >> 2) & 3];
    r.v[3] = s[swz & 3];
    if (neg) {
        r.v[0] = -r.v[0]; r.v[1] = -r.v[1];
        r.v[2] = -r.v[2]; r.v[3] = -r.v[3];
    }
    return r;
}

static void write_masked(float *dst, const vec4 *src, uint32_t mask)
{
    if (mask & 8) dst[0] = src->v[0];
    if (mask & 4) dst[1] = src->v[1];
    if (mask & 2) dst[2] = src->v[2];
    if (mask & 1) dst[3] = src->v[3];
}

static vec4 splat(float f)
{
    vec4 r;
    r.v[0] = r.v[1] = r.v[2] = r.v[3] = f;
    return r;
}

static vec4 run_mac(uint32_t op, vec4 a, vec4 b, vec4 c, int *a0)
{
    vec4 r = a;
    int i;

    switch (op) {
    case 1: break;                                            /* mov */
    case 2: for (i = 0; i < 4; i++) r.v[i] = a.v[i] * b.v[i]; break;
    case 3: for (i = 0; i < 4; i++) r.v[i] = a.v[i] + c.v[i]; break;
    case 4: for (i = 0; i < 4; i++) r.v[i] = a.v[i] * b.v[i] + c.v[i]; break;
    case 5: r = splat(a.v[0]*b.v[0] + a.v[1]*b.v[1] + a.v[2]*b.v[2]); break;
    case 6: r = splat(a.v[0]*b.v[0] + a.v[1]*b.v[1] + a.v[2]*b.v[2]
                      + b.v[3]); break;                        /* dph */
    case 7: r = splat(a.v[0]*b.v[0] + a.v[1]*b.v[1] + a.v[2]*b.v[2]
                      + a.v[3]*b.v[3]); break;
    case 8: r.v[0] = 1.0f; r.v[1] = a.v[1] * b.v[1];            /* dst */
            r.v[2] = a.v[2]; r.v[3] = b.v[3]; break;
    case 9: for (i = 0; i < 4; i++) r.v[i] = a.v[i] < b.v[i] ? a.v[i] : b.v[i]; break;
    case 10: for (i = 0; i < 4; i++) r.v[i] = a.v[i] >= b.v[i] ? a.v[i] : b.v[i]; break;
    case 11: for (i = 0; i < 4; i++) r.v[i] = a.v[i] < b.v[i] ? 1.0f : 0.0f; break;
    case 12: for (i = 0; i < 4; i++) r.v[i] = a.v[i] >= b.v[i] ? 1.0f : 0.0f; break;
    case 13: *a0 = (int)floorf(a.v[0] + 0.001f); break;         /* arl */
    default: break;
    }
    return r;
}

static vec4 run_ilu(uint32_t op, vec4 c)
{
    float x = c.v[0];
    vec4 r = c;

    switch (op) {
    case 1: break;                                            /* mov */
    case 2: r = splat(x == 0.0f ? INFINITY : 1.0f / x); break;  /* rcp */
    case 3: {                                                  /* rcc */
        float f = 1.0f / x;
        if (fabsf(f) < 5.42101e-20f) f = f < 0 ? -5.42101e-20f : 5.42101e-20f;
        if (fabsf(f) > 1.884467e19f) f = f < 0 ? -1.884467e19f : 1.884467e19f;
        r = splat(f);
        break;
    }
    case 4: r = splat(1.0f / sqrtf(fabsf(x))); break;           /* rsq */
    case 5: {                                                  /* exp */
        float fl = floorf(x);
        r.v[0] = exp2f(fl); r.v[1] = x - fl; r.v[2] = exp2f(x); r.v[3] = 1.0f;
        break;
    }
    case 6: {                                                  /* log */
        float ax = fabsf(x);
        if (ax == 0.0f) {
            r.v[0] = r.v[2] = -INFINITY; r.v[1] = 1.0f;
        } else {
            float e = floorf(log2f(ax));
            r.v[0] = e; r.v[1] = ax / exp2f(e); r.v[2] = log2f(ax);
        }
        r.v[3] = 1.0f;
        break;
    }
    case 7: {                                                  /* lit */
        float nl = c.v[0] > 0.0f ? c.v[0] : 0.0f;
        float nh = c.v[1] > 0.0f ? c.v[1] : 0.0f;
        float p = c.v[3] < -127.9961f ? -127.9961f
                : (c.v[3] > 127.9961f ? 127.9961f : c.v[3]);
        r.v[0] = 1.0f; r.v[1] = nl;
        r.v[2] = c.v[0] > 0.0f ? powf(nh, p) : 0.0f; r.v[3] = 1.0f;
        break;
    }
    default: break;
    }
    return r;
}

/* ---- decoded fast path ----------------------------------------------------
 *
 * vsh_run_ref below decodes every field of every instruction again for each
 * vertex (~20 bit-field reads per instruction) and reads all three sources
 * whatever the op uses. In heavy MvC2 fights that was ~420 ms of every 2 s on
 * the pushbuffer thread. Here a program is decoded once, from the start slot
 * to its final instruction, and kept until a program word or the start slot
 * changes; only the sources an op reads are fetched. The arithmetic is the
 * same code (run_mac / run_ilu / write_masked). RECOMP_VSH_NODECODE=1 uses
 * vsh_run_ref; RECOMP_VSH_VERIFY=1 runs both and counts any bitwise
 * difference ([VSH] verify line every 2^20 vertices). */
typedef struct { uint8_t neg, mux, reg, sw[4]; } VshSrc;
typedef struct {
    uint8_t mac, ilu, mac_mask, ilu_mask, tdst, omask, out_ilu, out_reg, rel, input, end, need;
    uint16_t oaddr, cidx;
    VshSrc src[3];
} VshIns;
static VshIns   s_dec[NV2A_VSH_SLOTS];
static uint32_t s_dec_n, s_dec_gen, s_dec_start = 0xFFFFFFFFu;

static void decode_src(const uint32_t *ins, int which, VshSrc *o)
{
    uint32_t swz;
    if (which == 0) {
        o->neg = (uint8_t)field(ins, 1, 8, 1); swz = field(ins, 1, 0, 8);
        o->mux = (uint8_t)field(ins, 2, 26, 2); o->reg = (uint8_t)field(ins, 2, 28, 4);
    } else if (which == 1) {
        o->neg = (uint8_t)field(ins, 2, 25, 1); swz = field(ins, 2, 17, 8);
        o->mux = (uint8_t)field(ins, 2, 11, 2); o->reg = (uint8_t)field(ins, 2, 13, 4);
    } else {
        o->neg = (uint8_t)field(ins, 2, 10, 1); swz = field(ins, 2, 2, 8);
        o->mux = (uint8_t)field(ins, 3, 28, 2);
        o->reg = (uint8_t)((field(ins, 2, 0, 2) << 2) | field(ins, 3, 30, 2));
    }
    o->sw[0] = (uint8_t)((swz >> 6) & 3); o->sw[1] = (uint8_t)((swz >> 4) & 3);
    o->sw[2] = (uint8_t)((swz >> 2) & 3); o->sw[3] = (uint8_t)(swz & 3);
}

static void decode_program(void)
{
    uint32_t s, n = 0;
    for (s = s_start_slot; s < NV2A_VSH_SLOTS; s++) {
        const uint32_t *ins = s_program[s];
        VshIns *d = &s_dec[n++];
        int k;
        d->mac = (uint8_t)field(ins, 1, 21, 4); d->ilu = (uint8_t)field(ins, 1, 25, 3);
        d->mac_mask = (uint8_t)field(ins, 3, 24, 4); d->ilu_mask = (uint8_t)field(ins, 3, 16, 4);
        d->tdst = (uint8_t)field(ins, 3, 20, 4);
        d->omask = (uint8_t)field(ins, 3, 12, 4); d->oaddr = (uint16_t)field(ins, 3, 3, 8);
        d->out_ilu = (uint8_t)field(ins, 3, 2, 1); d->out_reg = (uint8_t)field(ins, 3, 11, 1);
        d->rel = (uint8_t)field(ins, 3, 1, 1); d->end = (uint8_t)field(ins, 3, 0, 1);
        d->input = (uint8_t)field(ins, 1, 9, 4); d->cidx = (uint16_t)field(ins, 1, 13, 8);
        for (k = 0; k < 3; k++) decode_src(ins, k, &d->src[k]);
        /* Which sources the ops read: A for every MAC op; B for all but mov/add/arl; C for add/mad and the ILU. */
        d->need = 0;
        if (d->mac) {
            d->need |= 1;
            if (d->mac != 1 && d->mac != 3 && d->mac != 13) d->need |= 2;
            if (d->mac == 3 || d->mac == 4) d->need |= 4;
        }
        if (d->ilu) d->need |= 4;
        if (d->end) break;
    }
    s_dec_n = n; s_dec_gen = s_prog_gen; s_dec_start = s_start_slot;
}

static inline vec4 dec_read(const VshIns *d, const VshSrc *src, const float in[NV2A_VSH_INPUTS][4],
                            const vec4 *temp, const vec4 *opos, int a0)
{
    const float *s;
    vec4 r;
    if (src->mux == 1)
        s = (src->reg == 12) ? opos->v : (src->reg < 12 ? temp[src->reg].v : temp[0].v);
    else if (src->mux == 2)
        s = in[d->input];
    else {
        int ci = (int)d->cidx + (d->rel ? a0 : 0);
        if (ci < 0 || ci >= NV2A_VSH_CONSTANTS) ci = 0;
        s = s_const[ci];
    }
    r.v[0] = s[src->sw[0]]; r.v[1] = s[src->sw[1]]; r.v[2] = s[src->sw[2]]; r.v[3] = s[src->sw[3]];
    if (src->neg) { r.v[0] = -r.v[0]; r.v[1] = -r.v[1]; r.v[2] = -r.v[2]; r.v[3] = -r.v[3]; }
    return r;
}

static int vsh_run_dec(const float in[NV2A_VSH_INPUTS][4], Nv2aVshOutput *out)
{
    vec4 temp[12], opos;
    float outregs[13][4];
    int a0 = 0;
    uint32_t i;

    if (s_dec_gen != s_prog_gen || s_dec_start != s_start_slot)
        decode_program();
    memset(temp, 0, sizeof temp);
    memset(&opos, 0, sizeof opos);
    memset(outregs, 0, sizeof outregs);
    outregs[3][3] = outregs[4][3] = 1.0f;
    outregs[9][3] = outregs[10][3] = outregs[11][3] = outregs[12][3] = 1.0f;

    for (i = 0; i < s_dec_n; i++) {
        const VshIns *d = &s_dec[i];
        vec4 a = {{0, 0, 0, 0}}, b = {{0, 0, 0, 0}}, c = {{0, 0, 0, 0}};
        vec4 mres = {{0, 0, 0, 0}}, ires = {{0, 0, 0, 0}};
        if (d->need & 1) a = dec_read(d, &d->src[0], in, temp, &opos, a0);
        if (d->need & 2) b = dec_read(d, &d->src[1], in, temp, &opos, a0);
        if (d->need & 4) c = dec_read(d, &d->src[2], in, temp, &opos, a0);
        if (d->mac)
            mres = run_mac(d->mac, a, b, c, &a0);
        if (d->ilu)
            ires = run_ilu(d->ilu, c);
        if (d->mac && d->mac != 13 && d->mac_mask) {
            float *dst = d->tdst == 12 ? opos.v : (d->tdst < 12 ? temp[d->tdst].v : NULL);
            if (dst) write_masked(dst, &mres, d->mac_mask);
        }
        if (d->ilu && d->ilu_mask) {
            uint32_t it = d->mac ? 1u : d->tdst;      /* see vsh_run_ref */
            float *dst = it == 12 ? opos.v : (it < 12 ? temp[it].v : NULL);
            if (dst) write_masked(dst, &ires, d->ilu_mask);
        }
        if (d->omask) {
            const vec4 *src = d->out_ilu ? &ires : &mres;
            if (!d->out_reg) {
                if (s_cxt_write && d->oaddr < NV2A_VSH_CONSTANTS)
                    write_masked(s_const[d->oaddr], src, d->omask);
            } else if (d->oaddr == 0) {
                write_masked(opos.v, src, d->omask);
            } else if (d->oaddr < 13) {
                write_masked(outregs[d->oaddr], src, d->omask);
            }
        }
        if (d->end) {
            int k;
            memcpy(out->pos, opos.v, sizeof out->pos);
            for (k = 0; k < 4; k++) {
                float c0 = outregs[3][k], c1 = outregs[4][k];
                out->d0[k] = c0 > 1.0f ? 1.0f : (c0 >= 0.0f ? c0 : 0.0f);
                out->d1[k] = c1 > 1.0f ? 1.0f : (c1 >= 0.0f ? c1 : 0.0f);
            }
            memcpy(out->fog, outregs[5], sizeof out->fog);
            memcpy(out->tex[0], outregs[9], sizeof out->tex[0]);
            memcpy(out->tex[1], outregs[10], sizeof out->tex[1]);
            memcpy(out->tex[2], outregs[11], sizeof out->tex[2]);
            memcpy(out->tex[3], outregs[12], sizeof out->tex[3]);
            return 1;
        }
    }
    return 0;
}

static int vsh_run_ref(const float in[NV2A_VSH_INPUTS][4], Nv2aVshOutput *out);

/* 0 decoded (and the batch path), 1 reference, 2 verify */
static int vsh_mode(void)
{
    static int mode = -1;
    if (mode < 0)
        mode = getenv("RECOMP_VSH_NODECODE") ? 1 : getenv("RECOMP_VSH_VERIFY") ? 2 : 0;
    return mode;
}

/* ---- a batch at a time ------------------------------------------------------
 *
 * vsh_run_dec still walks every instruction with a copy of each source and a
 * branch for each field, for outputs nobody reads: on a phone's small cores it
 * was half of the pushbuffer thread. nv2a_vsh_batch_begin turns the decoded
 * program into short steps once per program:
 *   - steps whose result never reaches an output the caller reads are dropped
 *     (a back end takes the position, diffuse and texture 0's u and v);
 *   - constants are swizzled and negated beforehand, again only when one of
 *     them was written;
 *   - neighbouring DP4s (or DP3s) of one source against constants, which is
 *     how D3D multiplies by a matrix, become one step over four lanes. Each
 *     lane adds its products in the order the scalar code does, so the bits
 *     are the same;
 *   - registers are only cleared if the program reads them before writing.
 * It also says which inputs are read, so the caller fetches no others.
 * Compilers without vector types, relative addressing and the odd pair of ops
 * that overwrite each other's sources use the paths above.
 * RECOMP_VSH_VERIFY=1 compares this path too. */
static int s_batch_vec, s_batch_screen;

#if defined(__GNUC__) || defined(__clang__)     /* clang-cl does not define __GNUC__ */
#define VSH_VEC 1
#if defined(__aarch64__)
#include <arm_neon.h>
#endif
typedef float   vf __attribute__((vector_size(16)));
typedef int32_t vi __attribute__((vector_size(16)));

enum { R_TEMP = 0, R_POS = 12, R_OUT = 13, R_COUNT = 26, R_IN = 26, R_CONST = 42 };   /* register numbers of a step's operands */
enum { S_DP4M = 16, S_DP3M, S_ILU = 32 };        /* ops past the MAC's own */

typedef struct { const vf *p; vi sign; uint8_t swz, sw[4]; uint8_t tbl[16]; } VSrc;
typedef struct {
    uint8_t op, two;
    vf *d0, *d1;
    vi m0, m1;
    VSrc a, b, c;                       /* the ILU's source is c */
    vf col[4];                          /* S_DP4M, S_DP3M */
} VStep;
typedef struct { float *dst; uint8_t ci, neg, sw[4], stride, n; } VFix;   /* a constant to make ready */

static vf      s_vr[R_COUNT], s_vk[NV2A_VSH_SLOTS * 3], s_vin[NV2A_VSH_INPUTS];
static VStep   s_step[NV2A_VSH_SLOTS * 2 + 8];
static VFix    s_fix[NV2A_VSH_SLOTS * 4];
static uint8_t s_vinit[R_COUNT];
static int     s_nstep, s_nfix, s_nk, s_ninit, s_vec_ok;
static uint32_t s_vec_gen, s_vec_start = 0xFFFFFFFFu, s_vec_const, s_vec_inputs;
static int     s_vec_screen = -1;

static vi mask4(uint32_t m)
{
    vi r = { m & 8 ? -1 : 0, m & 4 ? -1 : 0, m & 2 ? -1 : 0, m & 1 ? -1 : 0 };
    return r;
}

/* The register a source names (constants: R_CONST), and the components of it that `lanes` of the source read. */
static int src_reg(const VshIns *d, const VshSrc *s)
{
    if (s->mux == 1) return s->reg <= 12 ? s->reg : 0;
    return s->mux == 2 ? R_IN + d->input : R_CONST;
}
static uint32_t src_comps(const VshSrc *s, uint32_t lanes)
{
    uint32_t r = 0;
    int k;
    for (k = 0; k < 4; k++) if (lanes & (8u >> k)) r |= 8u >> s->sw[k];
    return r;
}
static uint32_t mac_lanes(uint32_t op, uint32_t want) { return op == 5 ? 14u : op >= 6 && op <= 8 ? 15u : want; }
static uint32_t ilu_lanes(uint32_t op, uint32_t want) { return op == 1 ? want : op == 7 ? 15u : 8u; }

static void set_src(VSrc *o, const VshIns *d, const VshSrc *s)
{
    int r = src_reg(d, s), k, j;
    memset(o, 0, sizeof *o);
    if (r == R_CONST) {
        VFix *f = &s_fix[s_nfix++];
        o->p = &s_vk[s_nk++];
        f->dst = (float *)o->p; f->ci = (uint8_t)(d->cidx < NV2A_VSH_CONSTANTS ? d->cidx : 0);
        f->neg = s->neg; f->stride = 1; f->n = 4;
        memcpy(f->sw, s->sw, 4);
        return;
    }
    o->p = r >= R_IN ? &s_vin[r - R_IN] : &s_vr[r];
    for (k = 0; k < 4; k++) {
        o->sw[k] = s->sw[k];
        o->sign[k] = s->neg ? (int32_t)0x80000000u : 0;
        if (s->sw[k] != k || s->neg) o->swz = 1;
        for (j = 0; j < 4; j++) o->tbl[k * 4 + j] = (uint8_t)(s->sw[k] * 4 + j);
    }
}

typedef struct { VshIns d; uint32_t mt, mo, it, io; int treg, oreg; } VUse;   /* an instruction and the writes of it that count */

static void set_dst(VStep *t, int treg, uint32_t mt, int oreg, uint32_t mo)
{
    t->two = 0;
    t->d0 = &s_vr[mt ? treg : oreg]; t->m0 = mask4(mt ? mt : mo);
    if (mt && mo) { t->two = 1; t->d1 = &s_vr[oreg]; t->m1 = mask4(mo); }
}

static int one_bit(uint32_t m) { return m && !(m & (m - 1)); }

static void vec_compile(int screen)
{
    static VUse use[NV2A_VSH_SLOTS];
    uint32_t live[R_CONST] = {0};
    int i, k, n;

    s_vec_gen = s_prog_gen; s_vec_start = s_start_slot; s_vec_screen = screen; s_vec_const = 0;
    s_vec_ok = 0; s_nstep = s_nfix = s_nk = s_ninit = 0; s_vec_inputs = 0;
    if (s_dec_gen != s_prog_gen || s_dec_start != s_start_slot)
        decode_program();
    n = (int)s_dec_n;
    if (!n || !s_dec[n - 1].end) return;
    live[R_POS] = live[R_OUT + 3] = 15;
    live[R_OUT + 9] = screen ? 12 : 15;
    if (!screen) live[R_OUT + 4] = live[R_OUT + 5] = live[R_OUT + 10] = live[R_OUT + 11] = live[R_OUT + 12] = 15;
    /* Backwards: which writes are read later. */
    for (i = n - 1; i >= 0; i--) {
        const VshIns *d = &s_dec[i];
        VUse *u = &use[i];
        uint32_t want;
        int ireg = d->mac ? 1 : d->tdst;
        memset(u, 0, sizeof *u);
        u->d = *d;
        u->treg = d->tdst;
        u->oreg = d->oaddr == 0 ? R_POS : R_OUT + (d->oaddr < 13 ? d->oaddr : 0);
        if (d->mac == 13 || d->mac > 13 || d->rel) return;
        if (d->mac && d->tdst <= 12) u->mt = d->mac_mask & live[d->tdst];
        if (d->ilu && ireg <= 12) u->it = d->ilu_mask & live[ireg];
        if (d->omask && d->out_reg && d->oaddr < 13) {
            uint32_t w = d->omask & live[u->oreg];
            /* An output taken from a unit that did nothing is 0: not worth a step of its own. */
            if (w && !(d->out_ilu ? d->ilu : d->mac)) return;
            if (d->out_ilu) u->io = w; else u->mo = w;
        }
        if (u->mt) live[d->tdst] &= ~u->mt;
        if (u->it) live[ireg] &= ~u->it;
        if (u->mo | u->io) live[u->oreg] &= ~(u->mo | u->io);
        if ((want = u->mt | u->mo) != 0) {
            uint32_t l = mac_lanes(d->mac, want);
            for (k = 0; k < 3; k++) {
                int r = src_reg(d, &d->src[k]);
                if ((k == 2 ? (d->mac == 3 || d->mac == 4) : (d->need >> k) & 1) && r != R_CONST) live[r] |= src_comps(&d->src[k], l);
            }
        }
        if ((want = u->it | u->io) != 0) {
            int r = src_reg(d, &d->src[2]);
            if (r != R_CONST) live[r] |= src_comps(&d->src[2], ilu_lanes(d->ilu, want));
        }
    }
    for (i = 0; i < R_COUNT; i++) if (live[i]) s_vinit[s_ninit++] = (uint8_t)i;
    for (i = 0; i < NV2A_VSH_INPUTS; i++) if (live[R_IN + i]) s_vec_inputs |= 1u << i;

    for (i = 0; i < n; i++) {
        VUse *u = &use[i];
        const VshIns *d = &u->d;
        uint32_t mw = u->mt | u->mo, iw = u->it | u->io;
        VStep *t;
        if (mw) {
            int m = 0;
            /* A run of dot products of one source with constants, each writing one component of the same register. */
            if ((d->mac == 7 || d->mac == 5) && !iw && src_reg(d, &d->src[0]) != R_CONST) {
                int to_out = u->mo != 0, reg = to_out ? u->oreg : u->treg, areg = src_reg(d, &d->src[0]);
                uint32_t got = 0;
                for (m = 0; i + m < n && m < 4; m++) {
                    const VUse *q = &use[i + m];
                    uint32_t w = to_out ? q->mo : q->mt;
                    if (q->d.mac != d->mac || (q->it | q->io) || !one_bit(w) || (got & w)
                        || src_reg(&q->d, &q->d.src[1]) != R_CONST || src_reg(&q->d, &q->d.src[0]) != areg
                        || memcmp(&q->d.src[0], &d->src[0], sizeof(VshSrc)) != 0
                        || (to_out ? q->oreg : q->treg) != reg || reg == areg
                        || (to_out ? q->mt && (q->treg == areg || q->treg == reg) : q->mo != 0)) break;
                    got |= w;
                }
                if (m >= 2) {
                    t = &s_step[s_nstep++];
                    memset(t, 0, sizeof *t);
                    t->op = d->mac == 7 ? S_DP4M : S_DP3M;
                    set_src(&t->a, d, &d->src[0]);
                    t->d0 = &s_vr[reg]; t->m0 = mask4(got);
                    for (k = 0; k < m; k++) {
                        const VUse *q = &use[i + k];
                        uint32_t w = to_out ? q->mo : q->mt;
                        int lane = w == 8 ? 0 : w == 4 ? 1 : w == 2 ? 2 : 3;
                        VFix *f = &s_fix[s_nfix++];
                        f->dst = (float *)&t->col[0] + lane; f->stride = 4; f->n = d->mac == 7 ? 4 : 3;
                        f->ci = (uint8_t)(q->d.cidx < NV2A_VSH_CONSTANTS ? q->d.cidx : 0); f->neg = q->d.src[1].neg;
                        memcpy(f->sw, q->d.src[1].sw, 4);
                    }
                    for (k = 0; k < m; k++) {               /* the same value kept in a temporary as well */
                        const VUse *q = &use[i + k];
                        VshIns mv;
                        VshSrc s;
                        int lane;
                        if (!to_out || !q->mt) continue;
                        lane = q->mo == 8 ? 0 : q->mo == 4 ? 1 : q->mo == 2 ? 2 : 3;
                        memset(&mv, 0, sizeof mv); memset(&s, 0, sizeof s);
                        s.mux = 1; s.reg = 0; memset(s.sw, lane, 4);
                        t = &s_step[s_nstep++];
                        memset(t, 0, sizeof *t);
                        t->op = 1;
                        set_src(&t->a, &mv, &s);
                        t->a.p = &s_vr[reg]; t->a.swz = 1;
                        set_dst(t, q->treg, q->mt, 0, 0);
                    }
                    i += m - 1;
                    continue;
                }
            }
        }
        if (mw && iw) {
            /* Both units read before either writes. The MAC goes first unless it writes what the ILU reads. */
            int r = src_reg(d, &d->src[2]);
            uint32_t c = src_comps(&d->src[2], ilu_lanes(d->ilu, iw));
            if ((u->mt && u->treg == r && (u->mt & c)) || (u->mo && u->oreg == r && (u->mo & c))) return;
            if (u->mo && u->it && u->oreg == (d->mac ? 1 : d->tdst)) return;
        }
        if (mw) {
            t = &s_step[s_nstep++];
            memset(t, 0, sizeof *t);
            t->op = d->mac;
            set_src(&t->a, d, &d->src[0]);
            if (d->need & 2) set_src(&t->b, d, &d->src[1]);
            if (d->mac == 3 || d->mac == 4) set_src(&t->c, d, &d->src[2]);
            set_dst(t, u->treg, u->mt, u->oreg, u->mo);
        }
        if (iw) {
            t = &s_step[s_nstep++];
            memset(t, 0, sizeof *t);
            t->op = (uint8_t)(S_ILU + d->ilu);
            set_src(&t->c, d, &d->src[2]);
            set_dst(t, d->mac ? 1 : d->tdst, u->it, u->oreg, u->io);
        }
    }
    s_vec_ok = 1;
}

static inline vf vget(const VSrc *s)
{
    vf v = *s->p;
    if (!s->swz) return v;
#if defined(__aarch64__)
    return (vf)((vi)vqtbl1q_u8((uint8x16_t)v, vld1q_u8(s->tbl)) ^ s->sign);
#else
    { vf r = { v[s->sw[0]], v[s->sw[1]], v[s->sw[2]], v[s->sw[3]] }; return (vf)((vi)r ^ s->sign); }
#endif
}
static inline vf vsel(vi m, vf a, vf b) { return (vf)(((vi)a & m) | ((vi)b & ~m)); }
static inline vf vdup(float f) { vf r = { f, f, f, f }; return r; }

static void vsh_run_vec(Nv2aVshOutput *out)
{
    static const vf zero = {0, 0, 0, 0}, one = {1, 1, 1, 1};
    const VStep *t = s_step, *e = s_step + s_nstep;
    int i;

    for (i = 0; i < s_ninit; i++) {
        int r = s_vinit[i], o = r - R_OUT;
        vf z = { 0, 0, 0, o == 3 || o == 4 || o >= 9 ? 1.0f : 0.0f };
        s_vr[r] = z;
    }
    for (; t < e; t++) {
        vf r, a, b;
        switch (t->op) {
        case 1: r = vget(&t->a); break;
        case 2: r = vget(&t->a) * vget(&t->b); break;
        case 3: r = vget(&t->a) + vget(&t->c); break;
        case 4: r = vget(&t->a) * vget(&t->b); r = r + vget(&t->c); break;
        case 5: a = vget(&t->a) * vget(&t->b); r = vdup(a[0] + a[1] + a[2]); break;
        case 6: b = vget(&t->b); a = vget(&t->a) * b; r = vdup(a[0] + a[1] + a[2] + b[3]); break;
        case 7: a = vget(&t->a) * vget(&t->b); r = vdup(a[0] + a[1] + a[2] + a[3]); break;
        case 8: { vf q; a = vget(&t->a); b = vget(&t->b); q[0] = 1.0f; q[1] = a[1] * b[1]; q[2] = a[2]; q[3] = b[3]; r = q; break; }
        case 9: a = vget(&t->a); b = vget(&t->b); r = vsel((vi)(a < b), a, b); break;
        case 10: a = vget(&t->a); b = vget(&t->b); r = vsel((vi)(a >= b), a, b); break;
        case 11: r = vsel((vi)(vget(&t->a) < vget(&t->b)), one, zero); break;
        case 12: r = vsel((vi)(vget(&t->a) >= vget(&t->b)), one, zero); break;
        case S_DP4M: a = vget(&t->a);
            r = vdup(a[0]) * t->col[0]; r = r + vdup(a[1]) * t->col[1]; r = r + vdup(a[2]) * t->col[2]; r = r + vdup(a[3]) * t->col[3]; break;
        case S_DP3M: a = vget(&t->a);
            r = vdup(a[0]) * t->col[0]; r = r + vdup(a[1]) * t->col[1]; r = r + vdup(a[2]) * t->col[2]; break;
        default: { vec4 c, o; a = vget(&t->c); memcpy(&c, &a, 16); o = run_ilu(t->op - S_ILU, c); memcpy(&r, &o, 16); break; }
        }
        *t->d0 = vsel(t->m0, r, *t->d0);
        if (t->two) *t->d1 = vsel(t->m1, r, *t->d1);
    }
    memcpy(out->pos, &s_vr[R_POS], 16);
    {
        vf c = s_vr[R_OUT + 3];
        c = vsel((vi)(c > one), one, vsel((vi)(c >= zero), c, zero));
        memcpy(out->d0, &c, 16);
    }
    memcpy(out->tex[0], &s_vr[R_OUT + 9], 16);
    if (!s_vec_screen) {
        vf c = s_vr[R_OUT + 4];
        c = vsel((vi)(c > one), one, vsel((vi)(c >= zero), c, zero));
        memcpy(out->d1, &c, 16);
        memcpy(out->fog, &s_vr[R_OUT + 5], 16);
        memcpy(out->tex[1], &s_vr[R_OUT + 10], 48);
    }
}

static void vec_constants(void)
{
    int i, k;
    for (i = 0; i < s_nfix; i++) {
        const VFix *f = &s_fix[i];
        for (k = 0; k < f->n; k++) {
            float v = s_const[f->ci][f->sw[k]];
            f->dst[k * f->stride] = f->neg ? -v : v;
        }
    }
    s_vec_const = s_const_gen;
}
#else
static float s_bin[NV2A_VSH_INPUTS][4];
#endif

float (*nv2a_vsh_batch_inputs(void))[4]
{
#ifdef VSH_VEC
    return (float (*)[4])s_vin;
#else
    return s_bin;
#endif
}

uint32_t nv2a_vsh_batch_begin(int screen_only)
{
    s_batch_vec = 0;
    s_batch_screen = screen_only;
#ifdef VSH_VEC
    if (vsh_mode() != 1 && !s_cxt_write && !vsh_dump_enabled()) {
        if (s_vec_gen != s_prog_gen || s_vec_start != s_start_slot || s_vec_screen != screen_only)
            vec_compile(screen_only);
        if (s_vec_ok) {
            if (s_vec_const != s_const_gen)
                vec_constants();
            s_batch_vec = 1;
            if (vsh_mode() == 0)
                return s_vec_inputs;
        }
    }
#endif
    return 0xFFFFu;
}

int nv2a_vsh_batch_run(Nv2aVshOutput *out)
{
    const float (*in)[4] = (const float (*)[4])nv2a_vsh_batch_inputs();
#ifdef VSH_VEC
    if (s_batch_vec) {
        vsh_run_vec(out);
        if (vsh_mode() == 2) {
            static unsigned long long n, bad;
            Nv2aVshOutput r;
            int b = vsh_run_ref(in, &r);
            n++;
            if (!b || memcmp(out->pos, r.pos, 16) || memcmp(out->d0, r.d0, 16)
                || memcmp(out->tex[0], r.tex[0], s_batch_screen ? 8 : 16)
                || (!s_batch_screen && memcmp(out, &r, sizeof r))) {
                if (++bad <= 8)
                    fprintf(stderr, "  [VSH] batch MISMATCH #%llu: pos %g %g %g %g | ref %g %g %g %g, d0 %g/%g t %g/%g\n", bad,
                            out->pos[0], out->pos[1], out->pos[2], out->pos[3], r.pos[0], r.pos[1], r.pos[2], r.pos[3],
                            out->d0[0], r.d0[0], out->tex[0][0], r.tex[0][0]);
            }
            if ((n & 0x3FFFF) == 0)
                fprintf(stderr, "  [VSH] batch verify: %llu vertices, %llu mismatches\n", n, bad);
            *out = r;
            return b;
        }
        return 1;
    }
#endif
    return nv2a_vsh_run(in, out);
}

int nv2a_vsh_run(const float in[NV2A_VSH_INPUTS][4], Nv2aVshOutput *out)
{
    int mode = vsh_mode();
    if (mode == 0 && !s_cxt_write && !vsh_dump_enabled())
        return vsh_run_dec(in, out);
    if (mode == 2 && !s_cxt_write) {
        static unsigned long long n, bad;
        Nv2aVshOutput r;
        int a = vsh_run_dec(in, out), b = vsh_run_ref(in, &r);
        n++;
        if (a != b || (a && memcmp(out, &r, sizeof r) != 0)) {
            bad++;
            if (bad <= 8)
                fprintf(stderr, "  [VSH] verify MISMATCH #%llu: dec ret %d pos %g %g %g %g | ref ret %d pos %g %g %g %g\n",
                        bad, a, out->pos[0], out->pos[1], out->pos[2], out->pos[3], b, r.pos[0], r.pos[1], r.pos[2], r.pos[3]);
        }
        if ((n & 0xFFFFF) == 0)
            fprintf(stderr, "  [VSH] verify: %llu vertices, %llu mismatches\n", n, bad);
        *out = r;
        return b;
    }
    return vsh_run_ref(in, out);
}

/* The original interpreter: decodes every field per vertex. Kept as the reference and for the cases the decoded
 * path skips: RECOMP_VSH_DUMP, and programs that write constants (s_cxt_write), which are rare. */
static int vsh_run_ref(const float in[NV2A_VSH_INPUTS][4], Nv2aVshOutput *out)
{
    static int dump = -1;
    static uint32_t dumped[16];
    static int ndumped;
    vec4 temp[12], opos;
    float outregs[13][4];
    int a0 = 0;
    uint32_t s;

    if (dump < 0)
        dump = getenv("RECOMP_VSH_DUMP") != NULL;
    if (dump && ndumped < 16) {
        /* By content: titles reload different programs into the same slot. */
        uint32_t h = 2166136261u, t;
        int i, seen = 0;
        for (t = s_start_slot; t < NV2A_VSH_SLOTS; t++) {
            for (i = 0; i < 4; i++)
                h = (h ^ s_program[t][i]) * 16777619u;
            if (field(s_program[t], 3, 0, 1))
                break;
        }
        for (i = 0; i < ndumped; i++)
            if (dumped[i] == h) seen = 1;
        if (!seen) {
            dumped[ndumped++] = h;
            dump_program(s_start_slot);
        }
    }

    memset(temp, 0, sizeof temp);
    memset(&opos, 0, sizeof opos);
    memset(outregs, 0, sizeof outregs);
    outregs[3][3] = outregs[4][3] = 1.0f;      /* colours default opaque */
    /* Unwritten texture coordinates are (0,0,0,1), as xemu initialises them:
     * a projective stage divides by q, and q = 0 would put every texel of an
     * unwritten stage at infinity. */
    outregs[9][3] = outregs[10][3] = outregs[11][3] = outregs[12][3] = 1.0f;

    for (s = s_start_slot; s < NV2A_VSH_SLOTS; s++) {
        const uint32_t *ins = s_program[s];
        uint32_t mac = field(ins, 1, 21, 4), ilu = field(ins, 1, 25, 3);
        uint32_t mac_mask = field(ins, 3, 24, 4), ilu_mask = field(ins, 3, 16, 4);
        uint32_t tdst = field(ins, 3, 20, 4);
        uint32_t omask = field(ins, 3, 12, 4), oaddr = field(ins, 3, 3, 8);
        vec4 a = read_src(ins, 0, in, temp, &opos, a0);
        vec4 b = read_src(ins, 1, in, temp, &opos, a0);
        vec4 c = read_src(ins, 2, in, temp, &opos, a0);
        vec4 mres = {{0, 0, 0, 0}}, ires = {{0, 0, 0, 0}};

        if (mac)
            mres = run_mac(mac, a, b, c, &a0);
        if (ilu)
            ires = run_ilu(ilu, c);

        if (mac && mac != 13 && mac_mask) {
            float *d = tdst == 12 ? opos.v : (tdst < 12 ? temp[tdst].v : NULL);
            if (d) write_masked(d, &mres, mac_mask);
        }
        if (ilu && ilu_mask) {
            /* Paired with any MAC op, the ILU can only write R1 -- even when
             * the MAC half writes no temp at all. The D3D epilogue is exactly
             * that: `mul o[0].xyz` beside `rcc R1.x`, then `mad` with R1.x.
             * Sending the rcc to the temp field (R7 there) left R1.x at 0 and
             * put every vertex of every 3D batch at c[59]. */
            uint32_t it = mac ? 1u : tdst;
            float *d = it == 12 ? opos.v : (it < 12 ? temp[it].v : NULL);
            if (d) write_masked(d, &ires, ilu_mask);
        }
        if (omask) {
            const vec4 *src = field(ins, 3, 2, 1) ? &ires : &mres;
            if (!field(ins, 3, 11, 1)) {                  /* to c[] */
                if (s_cxt_write && oaddr < NV2A_VSH_CONSTANTS)
                    write_masked(s_const[oaddr], src, omask);
            } else if (oaddr == 0) {
                write_masked(opos.v, src, omask);
            } else if (oaddr < 13) {
                write_masked(outregs[oaddr], src, omask);
            }
        }
        if (field(ins, 3, 0, 1)) {
            memcpy(out->pos, opos.v, sizeof out->pos);
            /* The NV2A clamps the colour outputs to 0..1 before they are
             * interpolated, as the fixed-function path already does here.
             * Lighting programs push them well above 1 (SSX 3's riders), and
             * unclamped every lit model came out washed out. */
            for (int k = 0; k < 4; k++) {
                float c0 = outregs[3][k], c1 = outregs[4][k];
                out->d0[k] = c0 > 1.0f ? 1.0f : (c0 >= 0.0f ? c0 : 0.0f);
                out->d1[k] = c1 > 1.0f ? 1.0f : (c1 >= 0.0f ? c1 : 0.0f);
            }
            memcpy(out->fog, outregs[5], sizeof out->fog);
            memcpy(out->tex[0], outregs[9], sizeof out->tex[0]);
            memcpy(out->tex[1], outregs[10], sizeof out->tex[1]);
            memcpy(out->tex[2], outregs[11], sizeof out->tex[2]);
            memcpy(out->tex[3], outregs[12], sizeof out->tex[3]);
            return 1;
        }
    }
    return 0;
}
