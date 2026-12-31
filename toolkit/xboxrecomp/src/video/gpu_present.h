/* D3D11 presentation for the framebuffer window (see gpu_present.c). */
#ifndef XBOX_GPU_PRESENT_H
#define XBOX_GPU_PRESENT_H
#if defined(_WIN32)
#include <windows.h>
#include <stdint.h>

int  gpu_present_enabled(void);                 /* RECOMP_D3D_PRESENT=1 */
int  gpu_present_init(HWND hwnd, uint32_t width, uint32_t height);
/* width*height B8G8R8A8; returns 1 only when the present waited for vsync
 * (so the caller need not sleep), 0 when unpaced or nothing was shown. */
int  gpu_present_frame(const uint32_t *pixels);
int  gpu_present_active(void);
/* A render back end on another device hands over its frame in a shared, keyed-mutex texture. NULL goes back to
 * uploading the pixels given to gpu_present_frame. Any thread. */
void gpu_present_set_source(void *shared_handle, uint32_t width, uint32_t height);
void gpu_present_frame_ready(void);
/* 1 while frames are shown from that shared texture: the pixels given to gpu_present_frame are then not looked at,
 * so the window need not copy the guest framebuffer each flip. Any thread. */
int  gpu_present_from_source(void);
void gpu_present_set_vsync(int on);
void gpu_present_set_stretch(int on);       /* fill the window instead of keeping the frame's shape */
void gpu_present_set_upscale(int on);       /* Lanczos and sharpening when the frame is shown larger than drawn */
/* A border: a picture (B8G8R8A8, w x h, straight alpha over black) filling the window behind the frame, scaled to
 * cover it and centred, so it shows in the bars beside or above a frame kept at its shape. Copied; NULL removes it.
 * Not drawn with stretch on. Any thread. */
void gpu_present_set_border(const uint32_t *bgra, uint32_t w, uint32_t h);
/* A strip of the window's right side left to the title (a panel window of its own over it), px wide; the frame and
 * the border fit into the rest. 0: the whole window (patch 0039). Any thread. */
void gpu_present_set_reserve_right(uint32_t px);
int  gpu_present_idle_ms(void);             /* how long the window loop waits when nothing was shown */
void gpu_present_shutdown(void);
#endif
#endif
