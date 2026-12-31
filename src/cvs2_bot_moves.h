/* cvs2_bot_moves.h - the bot's move library: every row measured in the running game by the move lab
 * (cvs2_bot_lab.inc, scripts/movelab.py), none typed in by hand. */
#ifndef CVS2_BOT_MOVES_H
#define CVS2_BOT_MOVES_H
#include <stdint.h>
enum { MK_NORMAL, MK_AIR, MK_SPECIAL, MK_SUPER, MK_THROW, MK_MOVE };
enum { G_UNKNOWN, G_BLOCK, G_HIT, G_MISS };
#define ADV_NONE (-128)
/* seq: the buttons, facing right: direction as on a number pad, a b c = LP MP HP, x y z = LK MK HK, *frames held.
 * startup: frames from the first input until it met the opponent close by, -1 never. charge: of those, frames of holding
 * back/down first. far_t: the same at `reach`. damage: 1/100 of the game's units (a full bar is 144). */
typedef struct {
    uint8_t type, kind; const char *name, *seq;
    int16_t startup, charge, duration, reach_min, reach, far_t, damage, dx, rise;
    uint8_t stand, crouch; int8_t adv_hit, adv_block; int16_t cost;
    uint8_t r2, special, level, status, kick;
} Move;
typedef struct { uint8_t type; const char *first, *then; int16_t damage; } Combo;   /* `then` cancels `first`, and both hit */
const Move *moves_of(int type, int *n);
const Combo *combos_of(int type, int *n);
const Move *move_named(int type, const char *name);

typedef struct { int16_t to; uint16_t bits; } Seg;       /* until frame `to` */
#define MAXSEG 24
int seq_parse(const char *s, Seg *out, int quick, int skip_first);   /* number of segments */
#endif
