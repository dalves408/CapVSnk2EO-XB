/* The F1 sprite filter: see sprite_filter.c. */
#pragma once
#include <d3d11.h>
#include <stdint.h>

enum { SPRITE_FILTER_OFF, SPRITE_FILTER_XBR, SPRITE_FILTER_OMNISCALE, SPRITE_FILTER_SCALEFX };

extern unsigned sprite_filter_bad;      /* bit n: filter n does not work on this card */
int  sprite_filter_init(ID3D11Device *dev, ID3D11DeviceContext *ctx);
/* layer: premultiplied w x h. dst: the render target to composite over, dw x dh. smooth and sharpen: 0 off, 1 low, 2 high. depth (or NULL): the picture's, which
 * hides what is behind something nearer than z (0 to 1). steps: 1, or 0 to -4: a fine layer whose old pixels are to be taken back first (sprite_scale.h). box: the part of the layer with something in it, 0 to 1. ox, oy: how far right and down of its place, in dst's pixels. */
void sprite_filter_run(ID3D11ShaderResourceView *layer, uint32_t w, uint32_t h, int steps, const float *box, ID3D11RenderTargetView *dst, uint32_t dw, uint32_t dh,
                       int filter, int smooth, int sharpen, ID3D11DepthStencilView *depth, float z, float ox, float oy);
