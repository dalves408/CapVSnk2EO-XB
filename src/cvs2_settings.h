/* cvs2_settings.h - the player's settings (src/cvs2_settings.c), kept in <data>\settings.ini. */
#ifndef CVS2_SETTINGS_H
#define CVS2_SETTINGS_H
#include <stddef.h>
#include <stdint.h>
int  cvs2_ini_int(const char *sec, const char *key, int def);
void cvs2_ini_put(const char *sec, const char *key, int v);
void cvs2_ini_str(const char *sec, const char *key, const char *def, char *out, size_t n);
void cvs2_ini_put_str(const char *sec, const char *key, const char *v);      /* NULL or "": the line goes */
void cvs2_settings_init(void);                                               /* before the window and the pads */
void cvs2_settings_frame(void);                                              /* once a frame, on the game's thread */

int  cvs2_volume(int effects);                                               /* 0-100; 0 the music, 1 the effects and voices */
void cvs2_volume_set(int effects, int pct);

/* The game's Button Config: what each button of a pad does, in the game's own order. */
#define CVS2_BUTTONS 8                                                       /* X, Y, RB and RT, A, B, LB and LT, Back, and Back's second */
#define CVS2_ACTIONS 13
extern const char *const cvs2_action_name[CVS2_ACTIONS];
void cvs2_buttons_mine(uint8_t out[CVS2_BUTTONS]);
void cvs2_buttons_set(const uint8_t c[CVS2_BUTTONS]);
void cvs2_buttons_default(uint8_t out[CVS2_BUTTONS]);
/* What each of the pad's own buttons does in AC-ISM, RB and RT apart, LB and LT apart. */
#define CVS2_PAD 11                                                          /* X, Y, RB, RT, A, B, LB, LT, Back, and the sticks' clicks */
void cvs2_pad_mine(uint8_t out[CVS2_PAD]);
void cvs2_pad_set(const uint8_t a[CVS2_PAD]);
void cvs2_pad_default(uint8_t out[CVS2_PAD]);
/* The rest of the pad, for player 1 here. MAP_EO: what the same buttons do in an EO-ISM fight (cvs2_eo_name). MAP_NAV, everywhere: START and the d-pad's up, down, left, right as one of Start, Back, up, down, left, right,
 * none; then the left and the right stick as the left, the right, the d-pad, none. */
enum { MAP_EO, MAP_NAV = MAP_EO + CVS2_PAD, MAP_STICK = MAP_NAV + 5, CVS2_MAP = MAP_STICK + 2 };
#define CVS2_EO_ACTIONS 19
extern const char *const cvs2_eo_name[CVS2_EO_ACTIONS];
int  cvs2_map(int i);
int  cvs2_map_count(int i);                                                  /* how many choices */
void cvs2_map_set(int i, int v);
void cvs2_map_default(int first, int n);
void cvs2_buttons_loaded(void);                                              /* the game set its settings up, or loaded them */
void cvs2_buttons_saved(void);                                               /* the game is about to save them */

/* The keyboard's keys, by row of the toolkit's xbox_key_map. */
int  cvs2_key(int row);
void cvs2_key_set(int row, int vk);                                          /* the row that had this key gets the old one */
void cvs2_keys_default(void);

int  cvs2_rumble_strong(void);
void cvs2_rumble_strong_set(int on);
#endif
