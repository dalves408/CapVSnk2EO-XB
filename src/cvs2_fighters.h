/* cvs2_fighters.h - what the bot reads of a fighter. The same record layout in every region; the hook on the game's
 * input routine (scripts/patch_gen.py, pl_lever_set) hands over the record's address, so no region address is needed.
 * Found in the USA build by watching fights; how each was checked: docs/BOT.md. */
#ifndef CVS2_FIGHTERS_H
#define CVS2_FIGHTERS_H
#include <stdint.h>
#include <stddef.h>
extern ptrdiff_t g_xbox_mem_offset;
#define GP(a) ((uint8_t *)g_xbox_mem_offset + (uint32_t)(a))

/* held keys, as the game's own pad word */
enum { K_U = 1, K_D = 2, K_L = 4, K_R = 8, K_LK = 0x10, K_MK = 0x20, K_HK = 0x40, K_LP = 0x100, K_MP = 0x200, K_HP = 0x400 };

enum {  /* offsets in the record */
    F_TYPE = 0x001, F_R0 = 0x004, F_R1, F_R2, F_R3, F_X = 0x03C, F_Y = 0x040, F_DIR = 0x0A4,
    F_LEVEL = 0x142, F_HP = 0x144, F_HPMAX = 0x148, F_HIT = 0x153, F_JUMP = 0x157, F_DAMTYPE = 0x187, F_SHOTHIT = 0x194,
    F_GUARDMAX = 0x1A8, F_GUARD = 0x1A9, F_ATTACK = 0x1AF, F_SIDEDIR = 0x1B6, F_CROUCH = 0x1B7, F_GAUGE = 0x1E2, F_GROOVE = 0x1E9,
    F_STATUS = 0x1F8, F_KICK = 0x1F9, F_SPECIAL = 0x200, F_POWERUP = 0x208, F_OPPONENT = 0x3D4, F_PAD = 0x4D4,
    F_CONTROL = 0x4FF, F_SIDE = 0x52C, F_CPU = 0x52D
};
/* F_R1: what is happening to it */
enum { R1_FREE, R1_HIT, R1_THROWING, R1_THROWN, R1_WIN, R1_TIMEOVER, R1_BEATEN, R1_ENTRANCE };
/* F_R2 while R1_FREE */
enum { R2_STAND, R2_CROUCHING, R2_WALK, R2_JUMP, R2_CROUCH, R2_NORMAL, R2_GUARD, R2_SPECIAL, R2_SUPER };

typedef struct {
    int type, r0, r1, r2, r3, x, y, right, hp, hpmax, jump, attack, crouch, gauge, groove, special, level, status, kick, damtype, hit, shot, powerup;
} Fighter;

static inline void fighter_read(uint32_t w, Fighter *f)
{
    const uint8_t *p = GP(w);
#define S16(o) (*(const int16_t *)(p + (o)))
    f->type = p[F_TYPE]; f->r0 = p[F_R0]; f->r1 = p[F_R1]; f->r2 = p[F_R2]; f->r3 = p[F_R3];
    f->x = S16(F_X + 2); f->y = S16(F_Y + 2); f->right = p[F_SIDEDIR] != 0;
    f->hp = S16(F_HP); f->hpmax = S16(F_HPMAX); f->jump = p[F_JUMP]; f->attack = p[F_ATTACK]; f->crouch = p[F_CROUCH];
    f->gauge = S16(F_GAUGE); f->groove = p[F_GROOVE]; f->special = S16(F_SPECIAL); f->level = p[F_LEVEL];
    f->status = p[F_STATUS]; f->kick = p[F_KICK]; f->damtype = (int8_t)p[F_DAMTYPE]; f->hit = (int8_t)p[F_HIT];
    f->shot = (int8_t)p[F_SHOTHIT]; f->powerup = S16(F_POWERUP);
#undef S16
}
static inline int f_free(const Fighter *f)      /* can start anything */
{ return f->r0 == 1 && f->r1 == R1_FREE && !f->jump && (f->r2 <= R2_WALK || f->r2 == R2_CROUCH || f->r2 == R2_GUARD); }
static inline int f_attacking(const Fighter *f)
{ return f->r1 == R1_THROWING || (f->r1 == R1_FREE && (f->r2 == R2_NORMAL || f->r2 == R2_SPECIAL || f->r2 == R2_SUPER || f->attack)); }
static inline int f_blocked(const Fighter *f) { return f->r1 == R1_HIT && f->damtype == -1; }
static inline int f_hurt(const Fighter *f)    { return f->r1 == R1_THROWN || (f->r1 == R1_HIT && f->damtype != -1); }
#endif
