/* cvs2_ui.h - drawing for this port's own menus (src/cvs2_overlay.c): the F1 settings, the quit prompt, the online waiting card. */
#ifndef CVS2_UI_H
#define CVS2_UI_H

#include <windows.h>
#include <stdint.h>

/* The colours: scorched stone, metal and flame. */
#define UI_INK        RGB(17, 13, 12)
#define UI_PLATE      RGB(50, 44, 41)
#define UI_PLATE_HOT  RGB(92, 66, 46)
#define UI_EDGE       RGB(146, 130, 114)
#define UI_FLAME      RGB(255, 132, 16)
#define UI_FLAME_HI   RGB(255, 208, 72)
#define UI_EMBER      RGB(190, 34, 14)
#define UI_WHITE      RGB(255, 250, 240)
#define UI_TEXT       RGB(232, 222, 208)
#define UI_DIM        RGB(140, 128, 116)
#define UI_BOX        RGB(26, 20, 18)                                       /* where something is typed or listed */
#define UI_BOX_EDGE   RGB(92, 80, 70)
#define UI_RED_HOT    RGB(255, 98, 62)
#define UI_YELLOW     UI_FLAME_HI
#define UI_BOX_HOT    RGB(66, 38, 22)
#define UI_STRIPE     RGB(34, 27, 24)                                       /* every other line of a list */

typedef struct {
    float s;                              /* scale: 1.0 for the menu at its base size */
    HFONT title, art, strip, head, body, fine, key;
} UiFonts;

/* The dc of all of these has a 32-bit, top-down DIB section in it: shapes are written into its pixels. */
void ui_fonts_make(UiFonts *f, float scale);
void ui_fonts_free(UiFonts *f);
int  ui_px(const UiFonts *f, int v);

void ui_background(HDC dc, const RECT *r);                              /* the stone and the flame; kept until the size changes */
void ui_frame(HDC dc, const UiFonts *f, const RECT *r);                 /* its edge, with two corners cut */
int  ui_outside(int x, int y, int w, int h);                            /* a point of the page that the cut corners leave out */
BOOL ui_extent(HDC dc, const char *s, int n, SIZE *sz);                 /* GetTextExtentPoint32, TextOut and DrawText for UTF-8 */
BOOL ui_textout(HDC dc, int x, int y, const char *s, int n);
int  ui_drawtext(HDC dc, const char *s, int n, RECT *r, UINT fmt);
HBITMAP ui_dib(HDC dc, int w, int h);                                   /* what the dc needs in it */
void ui_edge_text(HDC dc, HFONT font, COLORREF c, const RECT *r, const char *s, UINT fmt, int edge);   /* a name; DT_LEFT, DT_CENTER or DT_RIGHT */
void ui_fit(HDC dc, HFONT font, char *s, size_t cap, int room);
void ui_plate(HDC dc, const RECT *r, COLORREF c0, COLORREF c1, int across, float alpha, float stroke);
enum { UI_WEAK_NET = 1, UI_SLOW_PC = 2 };
int  ui_trouble_icons(HDC dc, int x, int cy, int h, int flags, int draw);
void ui_emblem(HDC dc, int cx, int cy, int rad);
void ui_panel(HDC dc, const UiFonts *f, const RECT *r);                 /* dark, for text */
int  ui_note_box(HDC dc, const UiFonts *f, const RECT *r, const char *text);   /* a panel as high as its text needs; returns that */
void ui_round(HDC dc, const RECT *r, int radius, COLORREF fill, COLORREF edge, int edge_w);
void ui_text(HDC dc, HFONT font, COLORREF color, const RECT *r, const char *s, UINT fmt);
int  ui_text_w(HDC dc, HFONT font, const char *s);
void ui_title_text(HDC dc, HFONT font, const RECT *r, const char *s, UINT fmt, int outline);   /* hot metal; DT_LEFT, DT_CENTER or DT_RIGHT */
void ui_header(HDC dc, const UiFonts *f, const RECT *band, const char *above, const char *title);
void ui_tabs(HDC dc, const UiFonts *f, const RECT *band, const char *const *tabs, int n, int active, int hover, RECT *rects);
void ui_section(HDC dc, const UiFonts *f, const RECT *row, const char *text);
extern int ui_value_pct;                                                /* how much of a line its value takes, 48 % */
/* A setting: label at the left, "<  value  >" at the right. left and right get the arrows, empty without them. */
void ui_option_row(HDC dc, const UiFonts *f, const RECT *row, const char *label, const char *value, int selected, int hover, int disabled,
                   int arrows, RECT *left, RECT *right);
void ui_gauge(HDC dc, const UiFonts *f, const RECT *r, int pct, int hot);
void ui_button(HDC dc, const UiFonts *f, const RECT *r, const char *text, int primary, int selected, int hover);   /* primary: the red one */
void ui_cell(HDC dc, const UiFonts *f, const RECT *r, const char *text, int selected, int hover);                  /* a key of the on-screen keyboard */

/* Button prompts that match the device in use (cvs2_prompt.c): the keyboard, or an Xbox, PlayStation or Nintendo pad. */
enum { PR_KEYS, PR_XBOX, PR_PS4, PR_PS5, PR_NINTENDO, PR_RETRO };
int  cvs2_prompt_style(void);        /* the device used last */
int  cvs2_prompt_pad_style(void);    /* the pad used last (Xbox until one is): for what only a pad does */
void cvs2_prompt_set(int style);
void cvs2_prompt_key(void);          /* a key: the keyboard */
void cvs2_prompt_vk(unsigned vk);    /* the same, but not the on-screen MENU and ROOM buttons on Android */
void cvs2_prompt_click(void);        /* a click: the keyboard, but not a finger on Android */
void cvs2_prompt_poll(void);         /* the game's process: the pads */
int  cvs2_prompt_icon_style(void);   /* for the game's own button icons (cvs2_icons.c) */
int  cvs2_prompt_model(void);        /* 1: that pad is an Xbox 360 one, or Joy-Cons */
int  cvs2_prompt_forced(void);       /* the F1 menu's "Button icons" (settings.ini [input] prompts), as its list has them: 0 the device in use */
void cvs2_prompt_force(int v);
int  cvs2_face_swap(void);           /* face buttons swapped: bit 0 A and B, bit 1 X and Y (settings.ini [input] face_swap) */
void cvs2_face_swap_set(int bits);
extern int ui_face_swap;             /* the same, for the prompts: {A} shows the button pressed for A */
extern int ui_pad_model;              /* cvs2_prompt_model(), as last asked */
/* A pad button's icon, by the Xbox name of its place (A bottom, B right, X left, Y top; LB RB LT RT START BACK DPAD),
 * or a key ("k:Esc"), centred on cy, h high, from x; its width. draw 0: only measures. */
const char *ui_prompt_word(const char *tok, int style);   /* what the pad calls LB, RB, LT, RT, START, BACK */
int  ui_prompt_icon(HDC dc, const UiFonts *f, int x, int cy, int h, const char *tok, int style, int draw);
/* Text with icons in it: {A}, {LB}, {START}, {k:Enter}... DT_LEFT, DT_CENTER or DT_RIGHT; DT_VCENTER; DT_WORDBREAK
 * for more than one line. */
void ui_prompt_text(HDC dc, const UiFonts *f, HFONT font, COLORREF color, const RECT *r, const char *s, UINT fmt, int style);

/* The device as line art, "half" wide to each side of cx. lit: the button that glows, by its name as above; vk: the key that does. */
void ui_pad_art(HDC dc, int cx, int cy, int half, int style, int model, const char *lit);
void ui_keys_art(HDC dc, int cx, int cy, int half, int vk);

void ui_button_glyph(HDC dc, const UiFonts *f, const RECT *r, const char *text, const char *tok, int style, int primary, int selected, int hover);

#endif
