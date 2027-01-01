/* cvs2_icons.h - the button icons in the game's own screens, for the device in use (cvs2_icons.c). */
#ifndef CVS2_ICONS_H
#define CVS2_ICONS_H
#include <stdint.h>
#include "kernel/nv2a_backend.h"
#define ICONS_CELL 96               /* an icon is 32x32 in the game's sheet, and this here */
#define ICONS_W (ICONS_CELL * 8)    /* the sheet's two rows of eight */
#define ICONS_H (ICONS_CELL * 2)
#define ICONS_SHEET_HASH 0x21E6C6D4u /* which pixels of its first two rows are there */
#define ICONS_TW 256.0f             /* the part of the game's sheet it stands for, in its texels */
#define ICONS_TH 64.0f
/* NULL: draw as the game says. Otherwise the picture (0xAARRGGBB) this draw takes, as (u - du) * scale
 * and (v - dv) * scale; serial changes when the picture does. frame: any count of pictures. */
const uint32_t *cvs2_icons_for(const Nv2aBatch *b, const uint8_t *mem, unsigned frame, unsigned *serial,
                               float *du, float *dv, float *scale);
/* Each corner of such a draw: its place in that picture, and where the icon goes. */
void cvs2_icons_vertex(Nv2aVertex *q, float du, float dv, float k);
#endif
