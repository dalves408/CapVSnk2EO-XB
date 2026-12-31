/*
 * D3D11 presentation for the framebuffer window (fb_present.c).
 *
 * GDI shows each frame with StretchDIBits on a 16 ms timer, scaled on the
 * CPU. This puts a D3D11 device and a swap chain on the same window and
 * presents the flipped frame through it, vsync-paced. The frame (the guest's
 * A8R8G8B8, i.e. B8G8R8A8 in memory order) is uploaded into its own texture
 * and drawn into a back buffer the size of the window's client area,
 * letterboxed to the frame's aspect ratio on black -- the window can be any
 * size (or borderless fullscreen) without stretching the picture.
 *
 * Opt-in with RECOMP_D3D_PRESENT=1; anything that fails falls back to GDI.
 * Linear filtering, RECOMP_PRESENT_FILTER=point for sharp pixels;
 * RECOMP_PRESENT_VSYNC=0 presents without waiting for the display, as the
 * SDL window does.
 */
#if defined(_WIN32)
#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "gpu_present.h"

static ID3D11Device             *s_dev;
static ID3D11DeviceContext      *s_ctx;
static IDXGISwapChain           *s_chain;
static ID3D11RenderTargetView   *s_rtv;
static ID3D11Texture2D          *s_frame;      /* the guest frame, w x h */
static ID3D11ShaderResourceView *s_srv;
static ID3D11SamplerState       *s_samp;
static ID3D11VertexShader       *s_vs;
static ID3D11PixelShader        *s_ps;
static ID3D11Buffer             *s_cb;
/* The shared frame of a render back end: requested from its thread, opened on the window's. */
static void * volatile           s_src_handle;
static volatile uint32_t         s_src_w, s_src_h;
static volatile LONG             s_src_gen, s_src_open_gen, s_src_serial;
static LONG                      s_src_shown = -1;
static ID3D11Texture2D          *s_src_tex;
static ID3D11ShaderResourceView *s_src_srv;
static IDXGIKeyedMutex          *s_src_mutex;
static uint32_t                  s_src_tw, s_src_th;
static volatile int              s_stretch;
static volatile int              s_upscale;
static HWND                      s_hwnd;
static uint32_t                  s_w, s_h;      /* frame size */
static uint32_t                  s_bw, s_bh;    /* back buffer (client) size */
static volatile int              s_vsync = 1;

/* A triangle covering the viewport, from the vertex id; uv 0..1. A frame larger than the viewport is
 * averaged over the source pixels each output pixel covers (src = size, source pixels per output pixel):
 * one tap would throw most of a high render scale away. At or above its own size it is one tap. */
static const char s_hlsl[] =
    "Texture2D t : register(t0); SamplerState s : register(s0);\n"
    "cbuffer C : register(b0) { float4 src; };\n"
    "struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
    "V vs(uint i : SV_VertexID) { V o; float2 q = float2((i << 1) & 2, i & 2);\n"
    "  o.uv = q; o.p = float4(q * float2(2, -2) + float2(-1, 1), 0, 1); return o; }\n"
    "float4 ps(V i) : SV_Target {\n"
    "  float2 r = max(src.zw, 1.0);\n"
    "  int nx = (int)min(ceil(r.x), 8.0), ny = (int)min(ceil(r.y), 8.0);\n"
    "  float3 sum = 0; float2 c = i.uv * src.xy;\n"
    "  for (int y = 0; y < ny; y++) for (int x = 0; x < nx; x++) {\n"
    "    float2 o = ((float2(x, y) + 0.5) / float2(nx, ny) - 0.5) * r;\n"
    "    sum += t.Sample(s, (c + o) / src.xy).rgb; }\n"
    "  return float4(sum / (nx * ny), 1); }\n";

void gpu_present_set_source(void *shared_handle, uint32_t width, uint32_t height)
{
    s_src_handle = shared_handle;
    s_src_w = width;
    s_src_h = height;
    InterlockedIncrement(&s_src_gen);
}

/* Delay. The window used to present on every refresh with Windows' default queue, so a finished
 * frame stood behind older ones (measured finished to screen, 60 Hz: 41 ms, now 30). Now a new frame is presented the moment it is finished,
 * once, and takes the place of one still waiting (a flip-model chain, sync interval 0: Windows shows the newest at the
 * next refresh, whole, never torn). Without such a chain: at most one picture waits. RECOMP_PRESENT_MODEL (tests): blt
 * for the older kind of chain, old also with the queue as it was. */
static int    s_flip_model;
static HANDLE s_new_frame;                     /* set by gpu_present_frame_ready */
static int    s_low_delay = 1;
void gpu_present_frame_ready(void)
{
    InterlockedIncrement(&s_src_serial);
    if (s_new_frame) SetEvent(s_new_frame);
}
/* Before a frame is taken: one not shown yet. A title that draws nothing new is shown again
 * after 20 ms, so the window still follows its size and its messages. */
static void wait_for_frame(void)
{
    DWORD t0, spent;
    if (!s_low_delay || !s_vsync) return;
    if (!s_src_handle || !s_new_frame) return;
    t0 = GetTickCount();
    while (s_src_serial == s_src_shown && (spent = GetTickCount() - t0) < 20)
        WaitForSingleObject(s_new_frame, 20 - spent);
}
void gpu_present_set_vsync(int on) { s_vsync = on != 0; }
void gpu_present_set_stretch(int on) { s_stretch = on != 0; }

/* The right strip left to the title (patch 0039). */
static volatile LONG s_reserve;
void gpu_present_set_reserve_right(uint32_t px) { InterlockedExchange(&s_reserve, (LONG)px); }
void gpu_present_set_upscale(int on) { s_upscale = on != 0; }

/* Border-occupying decorations (gpu_present.h): the picture is handed over under a lock and becomes a texture on the
 * presenting thread at its next frame. */
static SRWLOCK                   s_border_lock = SRWLOCK_INIT;
static uint32_t                 *s_border_px;
static uint32_t                  s_border_w, s_border_h;
static volatile LONG             s_border_gen;
static LONG                      s_border_made;
static ID3D11Texture2D          *s_btex;
static ID3D11ShaderResourceView *s_bsrv;
static uint32_t                  s_btw, s_bth;
static ID3D11PixelShader        *s_bps;
static int                       s_bps_fail;
static const char s_border_hlsl[] =
    "Texture2D t : register(t0); SamplerState s : register(s0);\n"
    "struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
    "float4 pb(V i) : SV_Target { float4 c = t.Sample(s, i.uv); return float4(c.rgb * c.a, 1); }\n";

void gpu_present_set_border(const uint32_t *bgra, uint32_t w, uint32_t h)
{
    uint32_t *copy = NULL;
    if (bgra && w && h && w <= 16384 && h <= 16384) {
        copy = (uint32_t *)malloc((size_t)w * h * 4);
        if (copy) memcpy(copy, bgra, (size_t)w * h * 4);
    }
    AcquireSRWLockExclusive(&s_border_lock);
    free(s_border_px);
    s_border_px = copy;
    s_border_w = copy ? w : 0;
    s_border_h = copy ? h : 0;
    InterlockedIncrement(&s_border_gen);
    ReleaseSRWLockExclusive(&s_border_lock);
}

static void border_release(void)
{
    if (s_bsrv) { ID3D11ShaderResourceView_Release(s_bsrv); s_bsrv = NULL; }
    if (s_btex) { ID3D11Texture2D_Release(s_btex); s_btex = NULL; }
}

/* On the presenting thread: the texture for the latest picture handed over. */
static void border_follow(void)
{
    LONG gen = s_border_gen;
    if (gen == s_border_made)
        return;
    s_border_made = gen;
    border_release();
    if (!s_bps && !s_bps_fail) {
        ID3DBlob *b = NULL;
        D3DCompile(s_border_hlsl, sizeof s_border_hlsl - 1, "border", NULL, NULL, "pb", "ps_4_0", 0, 0, &b, NULL);
        if (!b || FAILED(ID3D11Device_CreatePixelShader(s_dev, ID3D10Blob_GetBufferPointer(b),
                                                        ID3D10Blob_GetBufferSize(b), NULL, &s_bps))) {
            s_bps_fail = 1;
            fprintf(stderr, "  [D3D] border shader failed; no border\n");
        }
        if (b) ID3D10Blob_Release(b);
    }
    AcquireSRWLockShared(&s_border_lock);
    if (s_border_px && s_bps) {
        D3D11_TEXTURE2D_DESC td;
        D3D11_SUBRESOURCE_DATA sd;
        ZeroMemory(&td, sizeof td);
        td.Width = s_border_w; td.Height = s_border_h; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        sd.pSysMem = s_border_px; sd.SysMemPitch = s_border_w * 4; sd.SysMemSlicePitch = 0;
        if (SUCCEEDED(ID3D11Device_CreateTexture2D(s_dev, &td, &sd, &s_btex))
            && SUCCEEDED(ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)s_btex, NULL, &s_bsrv))) {
            s_btw = s_border_w; s_bth = s_border_h;
        } else {
            border_release();
        }
    }
    ReleaseSRWLockShared(&s_border_lock);
}

/* The border, scaled to cover the back buffer and centred; the frame is drawn over its middle. */
static void border_draw(UINT aw)
{
    D3D11_VIEWPORT bv;
    float sc;
    ID3D11ShaderResourceView *none = NULL;
    border_follow();
    if (!s_bsrv || s_stretch || !s_btw || !s_bth)
        return;
    sc = (float)aw / (float)s_btw;
    if ((float)s_bh / (float)s_bth > sc) sc = (float)s_bh / (float)s_bth;
    bv.Width = (float)s_btw * sc; bv.Height = (float)s_bth * sc;
    bv.TopLeftX = ((float)aw - bv.Width) * 0.5f;
    bv.TopLeftY = ((float)s_bh - bv.Height) * 0.5f;
    bv.MinDepth = 0; bv.MaxDepth = 1;
    ID3D11DeviceContext_RSSetViewports(s_ctx, 1, &bv);
    ID3D11DeviceContext_IASetPrimitiveTopology(s_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_IASetInputLayout(s_ctx, NULL);
    ID3D11DeviceContext_VSSetShader(s_ctx, s_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(s_ctx, s_bps, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(s_ctx, 0, 1, &s_samp);
    ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, &s_bsrv);
    ID3D11DeviceContext_Draw(s_ctx, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, &none);
}

/* Upscaling: when the frame is shown larger than it was drawn, a Lanczos-3 resample (overshoot clamped to the
 * neighbouring pixels) followed by contrast-adaptive sharpening, instead of a bilinear stretch. Two passes: the resample
 * into a viewport-sized texture, then the sharpening into the back buffer. src = size, 1 / size. */
static const char s_up_hlsl[] =
    "Texture2D t0 : register(t0);\n"
    "cbuffer C : register(b0) { float4 src; };\n"
    "struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
    "static const float PI = 3.14159265;\n"
    "float lz(float x) { x = abs(x); if (x < 1e-4) return 1.0; if (x >= 3.0) return 0.0;\n"
    "  float a = PI * x; return 3.0 * sin(a) * sin(a / 3.0) / (a * a); }\n"
    "float3 ld(int2 p) { p = clamp(p, int2(0, 0), int2(src.xy) - 1); return t0.Load(int3(p, 0)).rgb; }\n"
    "float4 ps_up(V i) : SV_Target {\n"
    "  float2 pos = i.uv * src.xy - 0.5; int2 p0 = (int2)floor(pos); float2 f = pos - p0;\n"
    "  float wx[6], wy[6]; float sx = 0, sy = 0;\n"
    "  [unroll] for (int k = 0; k < 6; k++) { wx[k] = lz(k - 2 - f.x); wy[k] = lz(k - 2 - f.y); sx += wx[k]; sy += wy[k]; }\n"
    "  float3 acc = 0;\n"
    "  [unroll] for (int y = 0; y < 6; y++) { float3 row = 0;\n"
    "    [unroll] for (int x = 0; x < 6; x++) row += ld(p0 + int2(x - 2, y - 2)) * wx[x];\n"
    "    acc += row * wy[y]; }\n"
    "  acc /= (sx * sy);\n"
    "  float3 a = ld(p0), b = ld(p0 + int2(1, 0)), c = ld(p0 + int2(0, 1)), d = ld(p0 + int2(1, 1));\n"
    "  float3 mn = min(min(a, b), min(c, d)), mx = max(max(a, b), max(c, d));\n"
    "  return float4(clamp(acc, mn, mx), 1.0); }\n"
    "float4 ps_cas(V i) : SV_Target {\n"
    "  int2 p = (int2)(i.uv * src.xy);\n"
    "  float3 b = ld(p + int2(0, -1)), d = ld(p + int2(-1, 0)), e = ld(p), f = ld(p + int2(1, 0)), h = ld(p + int2(0, 1));\n"
    "  float3 mn = min(min(d, e), min(f, min(b, h))), mx = max(max(d, e), max(f, max(b, h)));\n"
    "  float3 amp = saturate(min(mn, 1.0 - mx) / max(mx, 1e-4)); amp = sqrt(amp);\n"
    "  float3 w = amp * (-1.0 / lerp(8.0, 5.0, 0.6));\n"
    "  float3 r = (w * (b + d + f + h) + e) / (1.0 + 4.0 * w);\n"
    "  return float4(saturate(r), 1.0); }\n";
static ID3D11PixelShader        *s_up_ps, *s_cas_ps;
static int                       s_up_fail;
static ID3D11Texture2D          *s_up_tex;
static ID3D11RenderTargetView   *s_up_rtv;
static ID3D11ShaderResourceView *s_up_srv;
static uint32_t                  s_up_w, s_up_h;

static void up_release_target(void)
{
    if (s_up_srv) { ID3D11ShaderResourceView_Release(s_up_srv); s_up_srv = NULL; }
    if (s_up_rtv) { ID3D11RenderTargetView_Release(s_up_rtv); s_up_rtv = NULL; }
    if (s_up_tex) { ID3D11Texture2D_Release(s_up_tex); s_up_tex = NULL; }
    s_up_w = s_up_h = 0;
}

static int up_ready(uint32_t w, uint32_t h)
{
    if (!s_up_ps && !s_up_fail) {
        ID3DBlob *b0 = NULL, *b1 = NULL;
        s_up_fail = 1;
        D3DCompile(s_up_hlsl, sizeof s_up_hlsl - 1, "up", NULL, NULL, "ps_up", "ps_4_0", 0, 0, &b0, NULL);
        D3DCompile(s_up_hlsl, sizeof s_up_hlsl - 1, "up", NULL, NULL, "ps_cas", "ps_4_0", 0, 0, &b1, NULL);
        if (b0 && b1
            && SUCCEEDED(ID3D11Device_CreatePixelShader(s_dev, ID3D10Blob_GetBufferPointer(b0), ID3D10Blob_GetBufferSize(b0), NULL, &s_up_ps))
            && SUCCEEDED(ID3D11Device_CreatePixelShader(s_dev, ID3D10Blob_GetBufferPointer(b1), ID3D10Blob_GetBufferSize(b1), NULL, &s_cas_ps)))
            s_up_fail = 0;
        if (b0) ID3D10Blob_Release(b0);
        if (b1) ID3D10Blob_Release(b1);
        if (s_up_fail) fprintf(stderr, "  [D3D] upscaler shaders failed; using the plain stretch\n");
    }
    if (s_up_fail)
        return 0;
    if (s_up_tex && s_up_w == w && s_up_h == h)
        return 1;
    up_release_target();
    {
        D3D11_TEXTURE2D_DESC td;
        ZeroMemory(&td, sizeof td);
        td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(ID3D11Device_CreateTexture2D(s_dev, &td, NULL, &s_up_tex))
            || FAILED(ID3D11Device_CreateRenderTargetView(s_dev, (ID3D11Resource *)s_up_tex, NULL, &s_up_rtv))
            || FAILED(ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)s_up_tex, NULL, &s_up_srv))) {
            up_release_target();
            return 0;
        }
    }
    s_up_w = w; s_up_h = h;
    return 1;
}

static void cb_set(float a, float b, float c, float d)
{
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ID3D11DeviceContext_Map(s_ctx, (ID3D11Resource *)s_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        float *p = (float *)m.pData;
        p[0] = a; p[1] = b; p[2] = c; p[3] = d;
        ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)s_cb, 0);
    }
}
int  gpu_present_idle_ms(void) { return s_src_handle && !s_vsync ? 1 : 16; }

static void source_close(void)
{
    if (s_src_mutex) { IDXGIKeyedMutex_Release(s_src_mutex); s_src_mutex = NULL; }
    if (s_src_srv)   { ID3D11ShaderResourceView_Release(s_src_srv); s_src_srv = NULL; }
    if (s_src_tex)   { ID3D11Texture2D_Release(s_src_tex); s_src_tex = NULL; }
}

/* On the window's thread: follow a change of the shared frame. Failing leaves the pixel upload. */
static void source_follow(void)
{
    LONG gen = s_src_gen;
    void *handle = s_src_handle;
    if (gen == s_src_open_gen)
        return;
    s_src_open_gen = gen;
    source_close();
    if (!handle)
        return;
    if (FAILED(ID3D11Device_OpenSharedResource(s_dev, (HANDLE)handle, &IID_ID3D11Texture2D, (void **)&s_src_tex))
        || FAILED(ID3D11Texture2D_QueryInterface(s_src_tex, &IID_IDXGIKeyedMutex, (void **)&s_src_mutex))
        || FAILED(ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)s_src_tex, NULL, &s_src_srv))) {
        fprintf(stderr, "  [D3D] could not open the render back end's frame; using the guest's pixels\n");
        source_close();
        return;
    }
    s_src_tw = s_src_w;
    s_src_th = s_src_h;
    s_src_shown = -1;
}

int gpu_present_enabled(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_D3D_PRESENT");
        on = e && *e && *e != '0';
    }
    return on;
}

static void client_size(uint32_t *w, uint32_t *h)
{
    RECT r;
    GetClientRect(s_hwnd, &r);
    *w = r.right > r.left ? (uint32_t)(r.right - r.left) : 1;
    *h = r.bottom > r.top ? (uint32_t)(r.bottom - r.top) : 1;
}

static int make_rtv(void)
{
    ID3D11Texture2D *back = NULL;
    HRESULT hr = IDXGISwapChain_GetBuffer(s_chain, 0, &IID_ID3D11Texture2D, (void **)&back);
    if (FAILED(hr))
        return 0;
    hr = ID3D11Device_CreateRenderTargetView(s_dev, (ID3D11Resource *)back, NULL, &s_rtv);
    ID3D11Texture2D_Release(back);
    return SUCCEEDED(hr);
}

static ID3DBlob *compile(const char *entry, const char *target)
{
    ID3DBlob *code = NULL, *err = NULL;
    HRESULT hr = D3DCompile(s_hlsl, sizeof s_hlsl - 1, "present", NULL, NULL, entry, target,
                            0, 0, &code, &err);
    if (FAILED(hr)) {
        fprintf(stderr, "  [D3D] present shader %s: %s\n", entry,
                err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "failed");
        if (err) ID3D10Blob_Release(err);
        return NULL;
    }
    if (err) ID3D10Blob_Release(err);
    return code;
}

int gpu_present_init(HWND hwnd, uint32_t width, uint32_t height)
{
    DXGI_SWAP_CHAIN_DESC sd;
    D3D11_TEXTURE2D_DESC td;
    D3D11_SAMPLER_DESC smp;
    ID3DBlob *vsb, *psb;
    HRESULT hr;
    const char *v = getenv("RECOMP_PRESENT_VSYNC"), *f = getenv("RECOMP_PRESENT_FILTER"),
               *m = getenv("RECOMP_PRESENT_MODEL");

    if (v && v[0] == '0')
        s_vsync = 0;
    s_hwnd = hwnd;
    s_w = width; s_h = height;
    client_size(&s_bw, &s_bh);
    ZeroMemory(&sd, sizeof sd);
    sd.BufferDesc.Width  = s_bw;
    sd.BufferDesc.Height = s_bh;
    sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count  = 1;
    sd.BufferUsage       = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount       = 1;
    sd.OutputWindow      = hwnd;
    sd.Windowed          = TRUE;
    sd.SwapEffect        = DXGI_SWAP_EFFECT_DISCARD;

    if (m && !strcmp(m, "old")) s_low_delay = 0;
    s_new_frame = CreateEventA(NULL, FALSE, FALSE, NULL);
    hr = E_FAIL;
    if (!m || !*m) {                           /* Windows 10 and later */
        sd.BufferCount = 3;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0,
                                           NULL, 0, D3D11_SDK_VERSION, &sd,
                                           &s_chain, &s_dev, NULL, &s_ctx);
        s_flip_model = SUCCEEDED(hr);
    }
    if (FAILED(hr)) {
        sd.BufferCount = 1;
        sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0,
                                           NULL, 0, D3D11_SDK_VERSION, &sd,
                                           &s_chain, &s_dev, NULL, &s_ctx);
    }
    if (SUCCEEDED(hr) && s_low_delay) {      /* the flip chain too: without it pictures pile up at times */
        IDXGIDevice1 *d1 = NULL;
        if (SUCCEEDED(ID3D11Device_QueryInterface(s_dev, &IID_IDXGIDevice1, (void **)&d1))) {
            IDXGIDevice1_SetMaximumFrameLatency(d1, 1);
            IDXGIDevice1_Release(d1);
        }
    }
    if (FAILED(hr)) {
        fprintf(stderr, "  [D3D] device/swap chain failed (0x%08lX); staying on GDI\n",
                (unsigned long)hr);
        return 0;
    }
    {
        /* Alt+Enter is the window's (borderless fullscreen, fb_present.c),
         * not DXGI's exclusive mode at 640x480. */
        IDXGIFactory *fac = NULL;
        if (SUCCEEDED(IDXGISwapChain_GetParent(s_chain, &IID_IDXGIFactory, (void **)&fac))) {
            IDXGIFactory_MakeWindowAssociation(fac, hwnd, DXGI_MWA_NO_ALT_ENTER);
            IDXGIFactory_Release(fac);
        }
    }
    ZeroMemory(&td, sizeof td);
    td.Width = width; td.Height = height; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ZeroMemory(&smp, sizeof smp);
    smp.Filter = (f && (f[0] == 'p' || f[0] == 'P')) ? D3D11_FILTER_MIN_MAG_MIP_POINT
                                                     : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    smp.MaxLOD = D3D11_FLOAT32_MAX;
    vsb = compile("vs", "vs_4_0");
    psb = compile("ps", "ps_4_0");
    {
        D3D11_BUFFER_DESC bd;
        ZeroMemory(&bd, sizeof bd);
        bd.ByteWidth = 16; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ID3D11Device_CreateBuffer(s_dev, &bd, NULL, &s_cb);
    }
    if (!vsb || !psb || !s_cb || !make_rtv()
        || FAILED(ID3D11Device_CreateTexture2D(s_dev, &td, NULL, &s_frame))
        || FAILED(ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)s_frame, NULL, &s_srv))
        || FAILED(ID3D11Device_CreateSamplerState(s_dev, &smp, &s_samp))
        || FAILED(ID3D11Device_CreateVertexShader(s_dev, ID3D10Blob_GetBufferPointer(vsb),
                                                  ID3D10Blob_GetBufferSize(vsb), NULL, &s_vs))
        || FAILED(ID3D11Device_CreatePixelShader(s_dev, ID3D10Blob_GetBufferPointer(psb),
                                                 ID3D10Blob_GetBufferSize(psb), NULL, &s_ps))) {
        fprintf(stderr, "  [D3D] present resources failed; staying on GDI\n");
        if (vsb) ID3D10Blob_Release(vsb);
        if (psb) ID3D10Blob_Release(psb);
        gpu_present_shutdown();
        return 0;
    }
    ID3D10Blob_Release(vsb);
    ID3D10Blob_Release(psb);
    fprintf(stderr, "  [D3D] presenting through D3D11 (%ux%u frame, vsync %s, %s filter)\n",
            width, height, s_vsync ? "on" : "off",
            smp.Filter == D3D11_FILTER_MIN_MAG_MIP_POINT ? "point" : "linear");
    return 1;
}

/* RECOMP_PRESENT_SHOT=<path>: when <path>.req exists, the next back buffer goes to <path>.bmp and the request is
 * removed. Screen capture cannot see a window Windows has given direct flip, and this shows what was really presented. */
static void shot_poll(void)
{
    static int checked;
    static const char *path;
    char req[MAX_PATH], bmp[MAX_PATH];
    ID3D11Texture2D *back = NULL, *st = NULL;
    D3D11_TEXTURE2D_DESC td;
    D3D11_MAPPED_SUBRESOURCE m;

    if (!checked) { checked = 1; path = getenv("RECOMP_PRESENT_SHOT"); }
    if (!path) return;
    snprintf(req, sizeof req, "%s.req", path);
    if (GetFileAttributesA(req) == INVALID_FILE_ATTRIBUTES) return;
    snprintf(bmp, sizeof bmp, "%s.bmp", path);
    if (SUCCEEDED(IDXGISwapChain_GetBuffer(s_chain, 0, &IID_ID3D11Texture2D, (void **)&back))) {
        ID3D11Texture2D_GetDesc(back, &td);
        td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; td.MiscFlags = 0;
        if (SUCCEEDED(ID3D11Device_CreateTexture2D(s_dev, &td, NULL, &st))) {
            ID3D11DeviceContext_CopyResource(s_ctx, (ID3D11Resource *)st, (ID3D11Resource *)back);
            if (SUCCEEDED(ID3D11DeviceContext_Map(s_ctx, (ID3D11Resource *)st, 0, D3D11_MAP_READ, 0, &m))) {
                FILE *f = fopen(bmp, "wb");
                if (f) {
                    BITMAPFILEHEADER fh;
                    BITMAPINFOHEADER ih;
                    uint32_t y;
                    memset(&fh, 0, sizeof fh); memset(&ih, 0, sizeof ih);
                    fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + td.Width * td.Height * 4;
                    ih.biSize = sizeof ih; ih.biWidth = (LONG)td.Width; ih.biHeight = -(LONG)td.Height; ih.biPlanes = 1; ih.biBitCount = 32;
                    fwrite(&fh, sizeof fh, 1, f); fwrite(&ih, sizeof ih, 1, f);
                    for (y = 0; y < td.Height; y++)
                        fwrite((const uint8_t *)m.pData + (size_t)y * m.RowPitch, td.Width, 4, f);
                    fclose(f);
                }
                ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)st, 0);
            }
            ID3D11Texture2D_Release(st);
        }
        ID3D11Texture2D_Release(back);
    }
    DeleteFileA(req);
}

/* Returns 0 when nothing was shown: the window is occluded or the display
 * is off, and Present does not wait for vsync then -- the caller must pace
 * itself instead of spinning. The pixels are read before this returns. */
int gpu_present_frame(const uint32_t *pixels)
{
    static const float black[4] = {0, 0, 0, 1};
    D3D11_VIEWPORT vp;
    uint32_t cw, ch, fw, fh;
    float sx, sy;
    UINT aw;
    int use_src, resized = 0;
    LONG serial;
    ID3D11ShaderResourceView *show;

    if (!s_rtv || !pixels)
        return 0;
    wait_for_frame();
    serial = s_src_serial;
    source_follow();
    use_src = s_src_srv != NULL;
    client_size(&cw, &ch);
    resized = cw != s_bw || ch != s_bh;
    /* With no wait for the display, a frame already shown is not shown again. */
    if (use_src && !s_vsync && !resized && serial == s_src_shown)
        return 0;
    if (cw != s_bw || ch != s_bh) {
        /* The window was resized (or went fullscreen): a back buffer its size. */
        ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 0, NULL, NULL);
        ID3D11RenderTargetView_Release(s_rtv);
        s_rtv = NULL;
        if (FAILED(IDXGISwapChain_ResizeBuffers(s_chain, 0, cw, ch, DXGI_FORMAT_UNKNOWN, 0))
            || !make_rtv())
            return 0;
        s_bw = cw; s_bh = ch;
    }
    if (!use_src)
        ID3D11DeviceContext_UpdateSubresource(s_ctx, (ID3D11Resource *)s_frame, 0, NULL,
                                              pixels, s_w * 4, 0);
    show = use_src ? s_src_srv : s_srv;
    fw = use_src ? s_src_tw : s_w;
    fh = use_src ? s_src_th : s_h;
    ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 1, &s_rtv, NULL);
    ID3D11DeviceContext_ClearRenderTargetView(s_ctx, s_rtv, black);
    {   /* the area left of a strip reserved for the title (patch 0039) */
        UINT r = (UINT)s_reserve;
        aw = r && s_bw > r + 64 ? s_bw - r : s_bw;
    }
    border_draw(aw);
    /* The largest rectangle of the frame's shape that fits, centred. */
    sx = (float)aw / (float)fw;
    sy = (float)s_bh / (float)fh;
    vp.Width = s_stretch ? (float)aw : (float)fw * (sx < sy ? sx : sy);
    vp.Height = s_stretch ? (float)s_bh : (float)fh * (sx < sy ? sx : sy);
    vp.TopLeftX = ((float)aw - vp.Width) * 0.5f;
    vp.TopLeftY = ((float)s_bh - vp.Height) * 0.5f;
    vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_RSSetViewports(s_ctx, 1, &vp);
    ID3D11DeviceContext_IASetPrimitiveTopology(s_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_IASetInputLayout(s_ctx, NULL);
    ID3D11DeviceContext_VSSetShader(s_ctx, s_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(s_ctx, s_ps, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(s_ctx, 0, 1, &s_cb);
    if (use_src && FAILED(IDXGIKeyedMutex_AcquireSync(s_src_mutex, 0, 50)))
        return 0;                       /* the back end has it: the next pass shows it */
    ID3D11DeviceContext_PSSetSamplers(s_ctx, 0, 1, &s_samp);
    {
        uint32_t uw = (uint32_t)vp.Width, uh = (uint32_t)vp.Height;
        if (s_upscale && uw && uh && (uint64_t)uw * uh > (uint64_t)fw * fh && up_ready(uw, uh)) {
            D3D11_VIEWPORT uvp = vp;
            ID3D11ShaderResourceView *none = NULL;
            uvp.TopLeftX = uvp.TopLeftY = 0;
            /* pass 1: resample to the shown size */
            ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 1, &s_up_rtv, NULL);
            ID3D11DeviceContext_RSSetViewports(s_ctx, 1, &uvp);
            cb_set((float)fw, (float)fh, 1.0f / (float)fw, 1.0f / (float)fh);
            ID3D11DeviceContext_PSSetShader(s_ctx, s_up_ps, NULL, 0);
            ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, &show);
            ID3D11DeviceContext_Draw(s_ctx, 3, 0);
            ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, &none);
            /* pass 2: sharpen into the window */
            ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 1, &s_rtv, NULL);
            ID3D11DeviceContext_RSSetViewports(s_ctx, 1, &vp);
            cb_set((float)uw, (float)uh, 1.0f / (float)uw, 1.0f / (float)uh);
            ID3D11DeviceContext_PSSetShader(s_ctx, s_cas_ps, NULL, 0);
            ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, &s_up_srv);
        } else {
            cb_set((float)fw, (float)fh, (float)fw / vp.Width, (float)fh / vp.Height);
            ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, &show);
        }
    }
    ID3D11DeviceContext_Draw(s_ctx, 3, 0);
    {
        ID3D11ShaderResourceView *none = NULL;
        ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, &none);
    }
    if (use_src) {
        ID3D11DeviceContext_Flush(s_ctx);
        IDXGIKeyedMutex_ReleaseSync(s_src_mutex, 0);
        s_src_shown = serial;
    }
    shot_poll();
    /* Paced only when Present waited for the vblank: with RECOMP_PRESENT_VSYNC=0
     * the caller keeps its own 16 ms sleep instead of spinning a core. */
    {
        int vsync = s_vsync, newest = vsync && s_flip_model && use_src;   /* paced by the frames themselves */
        return IDXGISwapChain_Present(s_chain, vsync && !newest ? 1 : 0, 0) == S_OK && vsync;
    }
}

void gpu_present_shutdown(void)
{
    source_close();
    up_release_target();
    border_release();
    if (s_bps)   { ID3D11PixelShader_Release(s_bps);          s_bps = NULL; }
    s_border_made = -1;
    if (s_cas_ps) { ID3D11PixelShader_Release(s_cas_ps);      s_cas_ps = NULL; }
    if (s_up_ps) { ID3D11PixelShader_Release(s_up_ps);        s_up_ps = NULL; }
    if (s_cb)    { ID3D11Buffer_Release(s_cb);                s_cb = NULL; }
    if (s_ps)    { ID3D11PixelShader_Release(s_ps);           s_ps = NULL; }
    if (s_vs)    { ID3D11VertexShader_Release(s_vs);          s_vs = NULL; }
    if (s_samp)  { ID3D11SamplerState_Release(s_samp);        s_samp = NULL; }
    if (s_srv)   { ID3D11ShaderResourceView_Release(s_srv);   s_srv = NULL; }
    if (s_frame) { ID3D11Texture2D_Release(s_frame);          s_frame = NULL; }
    if (s_rtv)   { ID3D11RenderTargetView_Release(s_rtv);     s_rtv = NULL; }
    if (s_chain) { IDXGISwapChain_Release(s_chain);           s_chain = NULL; }
    if (s_ctx)   { ID3D11DeviceContext_Release(s_ctx);        s_ctx = NULL; }
    if (s_dev)   { ID3D11Device_Release(s_dev);               s_dev = NULL; }
}

int gpu_present_active(void)
{
    return s_rtv != NULL;
}

int gpu_present_from_source(void)
{
    return s_rtv != NULL && s_src_handle != NULL && s_src_srv != NULL;
}
#endif
