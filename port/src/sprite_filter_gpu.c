/* sprite_filter_gpu.c - the F1 sprite filters on SDL3's GPU API: the passes of src/sprite_filter.c, with the same shaders
 * (their licenses are kept there), which port/shaders/build.sh compiles for Vulkan. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#include "render_gpu.h"
#include "../shaders/spirv.h"

enum { OFF, XBR, OMNISCALE, SCALEFX };      /* SPRITE_FILTER_... */
enum { PS_OMNI, PS_XBR0, PS_XBR1, PS_SFX0, PS_SFX1, PS_SFX2, PS_SFX3, PS_SFX4, PS_SMOOTH, PS_SHARPEN, PS_COPY, PS_OLD, PS_COUNT };         /* PS_OLD: PS_COPY, not blended */
enum { T_A, T_B, T_C, T_D, T_E, T_OUT, T_OUT2, T_OLD, T_COUNT };
#define RGBA8 SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM
#define FLT   SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT
#define PIC   SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM

typedef struct { SDL_GPUTexture *tex; uint32_t w, h; SDL_GPUTextureFormat fmt; } Tg;
#define S(n) { n, sizeof n }
static const struct { const uint32_t *code; size_t size; } k_src[PS_COUNT] = { S(spv_sf_omni), S(spv_sf_xbr0), S(spv_sf_xbr1), S(spv_sf_sfx0), S(spv_sf_sfx1),
    S(spv_sf_sfx2), S(spv_sf_sfx3), S(spv_sf_sfx4), S(spv_sf_smooth), S(spv_sf_sharpen), S(spv_sf_copy), S(spv_sf_copy) };
static SDL_GPUGraphicsPipeline *s_pipe[PS_COUNT];
static SDL_GPUShader *s_vs;
static SDL_GPUSampler *s_point, *s_linear;
static Tg s_ta[3][T_COUNT], *s_t = s_ta[0];        /* for each width a layer can have: src/sprite_filter.c */
static float s_vx, s_vw;
static int s_failed;
static int s_no[PS_COUNT + 1];                       /* a shader the card would not take; the last: s_over */
/* What this card cannot do: bit n, filter n. Seen in time, its sprites are laid over as they are (once), and from the next frame on they are drawn
 * as with the filter off. Without this the fighters were missing. */
volatile unsigned port_sprite_filter_bad;
static void not_this(unsigned bits)
{
    if ((port_sprite_filter_bad & bits) == bits) return;
    port_sprite_filter_bad |= bits;
    fprintf(stderr, "[SPRITEFILTER] %s: does not work on this card, off\n", bits == ~0u ? "all sprite filters" : bits == 1u << XBR ? "xBR" : bits == 1u << OMNISCALE ? "OmniScale" : "ScaleFX");
}

static SDL_GPUGraphicsPipeline *s_over;             /* PS_COPY with the picture's depth */
static struct { SDL_GPUTexture *ds; SDL_GPUTextureFormat fmt; float z, x, y; } s_o;      /* the last pass, over the picture */
static SDL_GPUGraphicsPipeline *pipe_of(int id, SDL_GPUTextureFormat fmt)
{
    const int deep = id == PS_COPY && s_o.ds;
    SDL_GPUGraphicsPipelineCreateInfo c;
    SDL_GPUColorTargetDescription ct;
    SDL_GPUShader *fs;
    char name[64];
    if ((deep ? s_over : s_pipe[id]) || s_failed || s_no[deep ? PS_COUNT : id]) return deep ? s_over : s_pipe[id];
    if (!s_vs) {
        SDL_GPUSamplerCreateInfo sc;
        memset(&sc, 0, sizeof sc);
        sc.address_mode_u = sc.address_mode_v = sc.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        s_point = SDL_CreateGPUSampler(g_port_gpu, &sc);
        sc.min_filter = sc.mag_filter = SDL_GPU_FILTER_LINEAR;
        s_linear = SDL_CreateGPUSampler(g_port_gpu, &sc);
        s_vs = port_gpu_shader(spv_quad_vert, sizeof spv_quad_vert, 0, 0, 1);
        if (!s_vs || !s_point || !s_linear) { s_failed = 1; return NULL; }
    }
    if (!(fs = port_gpu_shader(k_src[id].code, k_src[id].size, 1, 2, 1))) { s_no[deep ? PS_COUNT : id] = 1; return NULL; }
    memset(&c, 0, sizeof c); memset(&ct, 0, sizeof ct);
    c.vertex_shader = s_vs; c.fragment_shader = fs; c.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP;
    ct.format = fmt;
    if (id == PS_COPY) {                    /* over the picture; everything is premultiplied */
        ct.blend_state.enable_blend = true;
        ct.blend_state.src_color_blendfactor = ct.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        ct.blend_state.dst_color_blendfactor = ct.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        ct.blend_state.color_blend_op = ct.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    }
    c.target_info.color_target_descriptions = &ct; c.target_info.num_color_targets = 1;
    if (deep) {
        c.target_info.has_depth_stencil_target = true; c.target_info.depth_stencil_format = s_o.fmt;
        c.depth_stencil_state.enable_depth_test = true; c.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    }
    snprintf(name, sizeof name, "sprite filter shader %d%s", id, deep ? " with depth" : "");
    if (!(*(deep ? &s_over : &s_pipe[id]) = port_gpu_pipeline(&c, name))) s_no[deep ? PS_COUNT : id] = 1;
    SDL_ReleaseGPUShader(g_port_gpu, fs);
    return deep ? s_over : s_pipe[id];
}

static Tg *target(int id, uint32_t w, uint32_t h, SDL_GPUTextureFormat fmt)
{
    Tg *t = &s_t[id];
    if (t->tex && (t->w != w || t->h != h || t->fmt != fmt)) { SDL_ReleaseGPUTexture(g_port_gpu, t->tex); t->tex = NULL; }
    if (!t->tex) { t->tex = port_gpu_texture(w, h, fmt, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, 1); t->w = w; t->h = h; t->fmt = fmt; }
    return t->tex ? t : NULL;
}

/* One full-screen pass; the numbers a shader gets are src/sprite_filter.c's. */
/* The pixels of a target dw x dh (at ox, oy) that the run's part needs, with `edge` of the source layer's w x h around it. */
static void cut_of(int *o, const float *box, float edge, uint32_t w, uint32_t h, uint32_t dw, uint32_t dh, float ox, float oy)
{
    const float a[4] = { ox + (box[0] - edge / (float)w) * (float)dw, oy + (box[1] - edge / (float)h) * (float)dh, ox + (box[2] + edge / (float)w) * (float)dw + 1, oy + (box[3] + edge / (float)h) * (float)dh + 1 };
    int i;
    for (i = 0; i < 4; i++) o[i] = a[i] < 0 ? 0 : a[i] > 16384 ? 16384 : (int)a[i];
}
static float s_box[4]; static uint32_t s_lw, s_lh; static int s_dw, s_dh;     /* and the picture */
#define SF_EDGE 12.0f                                   /* src/sprite_scale.h */
static int pass(SDL_GPUCommandBuffer *cb, int ps, SDL_GPUTexture *dst, SDL_GPUTextureFormat fmt, uint32_t dw, uint32_t dh, SDL_GPUTexture *a, SDL_GPUTexture *b,
                 uint32_t sw, uint32_t sh, SDL_GPUSampler *smp, float extra, float radius)
{
    static const float quad[8] = { -1, 1, 1, -1, 0, 0, 1, 1 };
    const float u[8] = { (float)sw, (float)sh, ps == PS_SMOOTH ? radius : 1.0f / (float)sw, 1.0f / (float)sh, (float)dw, (float)dh, 1.0f / (float)dw, extra };
    SDL_GPUGraphicsPipeline *p = pipe_of(ps, fmt);
    SDL_GPUTextureSamplerBinding t[2];
    SDL_GPUColorTargetInfo ct; SDL_GPUDepthStencilTargetInfo dt;
    SDL_GPURenderPass *rp;
    if (!p) return 0;
    memset(&ct, 0, sizeof ct);
    ct.texture = dst; ct.store_op = SDL_GPU_STOREOP_STORE; ct.load_op = ps == PS_COPY ? SDL_GPU_LOADOP_LOAD : ps == PS_OLD ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_DONT_CARE;
    ct.cycle = ps != PS_COPY;
    t[0].texture = a; t[1].texture = b ? b : a; t[0].sampler = t[1].sampler = smp ? smp : s_point;
    memset(&dt, 0, sizeof dt);
    dt.texture = s_o.ds; dt.load_op = dt.stencil_load_op = SDL_GPU_LOADOP_LOAD; dt.store_op = dt.stencil_store_op = SDL_GPU_STOREOP_STORE;
    rp = SDL_BeginGPURenderPass(cb, &ct, 1, ps == PS_COPY && s_o.ds ? &dt : NULL);
    SDL_BindGPUGraphicsPipeline(rp, p);
    if (ps == PS_COPY) { SDL_GPUViewport vp = { s_o.x, s_o.y, (float)dw, (float)dh, s_o.z, s_o.z }; SDL_SetGPUViewport(rp, &vp); }
    if (ps == PS_OLD) { SDL_GPUViewport vp = { s_vx, 0, s_vw, (float)dh, 0, 1 }; SDL_SetGPUViewport(rp, &vp); }
    {   SDL_Rect r; int q[4]; const int last = ps == PS_COPY;
        cut_of(q, s_box, last ? 4.0f : SF_EDGE, s_lw, s_lh, dw, dh, last ? s_o.x : 0, last ? s_o.y : 0);
        if (last) { if (q[2] > s_dw) q[2] = s_dw; if (q[3] > s_dh) q[3] = s_dh; } else { if (q[2] > (int)dw) q[2] = (int)dw; if (q[3] > (int)dh) q[3] = (int)dh; }
        r.x = q[0]; r.y = q[1]; r.w = q[2] > q[0] ? q[2] - q[0] : 0; r.h = q[3] > q[1] ? q[3] - q[1] : 0; SDL_SetGPUScissor(rp, &r); }
    SDL_BindGPUFragmentSamplers(rp, 0, t, 2);
    SDL_PushGPUVertexUniformData(cb, 0, quad, sizeof quad);
    SDL_PushGPUFragmentUniformData(cb, 0, u, sizeof u);
    SDL_DrawGPUPrimitives(rp, 4, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    return 1;
}

void port_sprite_filter(SDL_GPUCommandBuffer *cb, SDL_GPUTexture *layer, uint32_t w, uint32_t h, int steps, const float *box, SDL_GPUTexture *dst, uint32_t dw, uint32_t dh,
                        int filter, int smooth, int sharpen, SDL_GPUTexture *ds, SDL_GPUTextureFormat dsfmt, float z, float ox, float oy)
{
    static const float k_smooth[3] = { 0, 0.45f, 0.9f }, k_sharp[3] = { 0, 0.35f, 0.85f };
    SDL_GPUTexture *cur = layer;
    uint32_t cw = w, ch = h;
    int ok = 1;
    s_t = s_ta[steps <= 0 ? 2 : w > 320 ? 1 : 0];
    if (box[2] <= box[0] || box[3] <= box[1]) return;
    memcpy(s_box, box, sizeof s_box); s_lw = w; s_lh = h; s_dw = (int)dw; s_dh = (int)dh;
    if (steps <= 0) {
        Tg *o = target(T_OLD, 390, h, RGBA8);
        if (!o) { not_this(~0u); return; }
        s_vx = (float)-steps * 0.6f; s_vw = (float)w * 0.6f; s_lw = 390;
        s_box[0] = (s_box[0] * s_vw + s_vx) / 390.0f; s_box[2] = (s_box[2] * s_vw + s_vx) / 390.0f;
        if (!pass(cb, PS_OLD, o->tex, RGBA8, 390, h, layer, NULL, w, h, s_point, 0, 0)) { not_this(~0u); return; }
        ox += (float)steps * (float)dw / (float)w; dw = dw * 65 / 64; layer = cur = o->tex; w = cw = 390;
    }
    s_o.ds = ds; s_o.fmt = dsfmt; s_o.z = z < 0 ? 0 : z > 1 ? 1 : z; s_o.x = ox; s_o.y = oy;
    if (filter == OMNISCALE) {
        Tg *out = target(T_OUT, dw, dh, RGBA8);
        ok = out && pass(cb, PS_OMNI, out->tex, RGBA8, dw, dh, layer, NULL, w, h, NULL, 0, 0);
        if (ok) { cur = out->tex; cw = dw; ch = dh; }
    } else if (filter == XBR) {
        Tg *info = target(T_A, w, h, RGBA8), *big = target(T_B, w * 3, h * 3, RGBA8);
        ok = info && big && pass(cb, PS_XBR0, info->tex, RGBA8, w, h, layer, NULL, w, h, NULL, 0, 0)
          && pass(cb, PS_XBR1, big->tex, RGBA8, w * 3, h * 3, info->tex, layer, w, h, NULL, 0, 0);
        if (ok) { cur = big->tex; cw = w * 3; ch = h * 3; }
    } else if (filter == SCALEFX) {
        Tg *a = target(T_A, w, h, FLT), *b = target(T_B, w, h, FLT), *c = target(T_C, w, h, RGBA8), *d = target(T_D, w, h, RGBA8), *e = target(T_E, w * 3, h * 3, RGBA8);
        ok = a && b && c && d && e && pass(cb, PS_SFX0, a->tex, FLT, w, h, layer, NULL, w, h, NULL, 0, 0)
          && pass(cb, PS_SFX1, b->tex, FLT, w, h, a->tex, NULL, w, h, NULL, 0, 0)
          && pass(cb, PS_SFX2, c->tex, RGBA8, w, h, b->tex, a->tex, w, h, NULL, 0, 0)
          && pass(cb, PS_SFX3, d->tex, RGBA8, w, h, c->tex, NULL, w, h, NULL, 0, 0)
          && pass(cb, PS_SFX4, e->tex, RGBA8, w * 3, h * 3, d->tex, layer, w, h, NULL, 0, 0);
        if (ok) { cur = e->tex; cw = w * 3; ch = h * 3; }
    }
    if (!ok) { not_this(1u << filter); smooth = sharpen = 0; }
    if (smooth > 0 && smooth < 3) {
        Tg *t = target(cur == s_t[T_OUT].tex ? T_OUT2 : T_OUT, cw, ch, RGBA8);
        float radius = (float)cw / (float)w * 0.5f;
        if (t && pass(cb, PS_SMOOTH, t->tex, RGBA8, cw, ch, cur, NULL, cw, ch, NULL, k_smooth[smooth], radius < 1.0f ? 1.0f : radius)) cur = t->tex;
    }
    if (sharpen > 0 && sharpen < 3) {
        Tg *t = target(cur == s_t[T_OUT].tex ? T_OUT2 : T_OUT, cw, ch, RGBA8);
        if (t && pass(cb, PS_SHARPEN, t->tex, RGBA8, cw, ch, cur, NULL, cw, ch, NULL, k_sharp[sharpen], 0)) cur = t->tex;
    }
    if (!pass(cb, PS_COPY, dst, PIC, dw, dh, cur, NULL, cw, ch, !ok || (cw == dw && ch == dh) ? s_point : s_linear, 0, 0)) not_this(~0u);
}
