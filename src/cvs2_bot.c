/* cvs2_bot.c - a bot that plays one side of a fight, or both. The MvC2 port's bot, rebuilt for this game.
 *
 * It takes a side over by clearing the fighter's "the game's CPU plays it" flag and handing the game's own input routine
 * a pad word (six buttons, so AC-ISM), the same inputs a person would make. It sees only what a person could see (where
 * both are, what each is doing, health), and that with a reaction delay. What it knows of the characters is the move
 * library, measured in this game by the move lab (cvs2_bot_lab.inc).
 *
 * Off by default: F10 turns it on and off. CVS2_BOT=1 starts with it on; CVS2_BOT_LEVEL=1..10 (6) is its skill;
 * CVS2_BOT_SIDE=1|2|both picks the side (default: the CPU's side, else player 2); CVS2_BOT_LOG=<file> writes its
 * decisions; CVS2_BOT_SEED=<n> varies them. docs/BOT.md explains it. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cvs2_fighters.h"
#include "cvs2_replay.h"
#include "cvs2_bot_moves.h"

extern int (*xbox_fb_key_hook)(unsigned vk, long lparam, int down);
extern volatile const wchar_t *xbox_fb_title_note;

static volatile LONG s_on;
static int s_level = 6, s_want = -1;       /* s_want: 0, 1, 2 both, -1 by itself */
static uint32_t s_seed = 1;
static int s_cpu;                          /* CVS2_BOT_CPU=1|2: make the game's CPU play that side (tests) */
static unsigned s_hz;                      /* CVS2_BOT_HZ: tests run faster than 60 once a fight starts */
extern void xbox_set_vblank_hz(unsigned hz);
extern volatile int cvs2_no_draw;
static FILE *s_log;
static wchar_t s_note[96];

#define HIST 64
typedef struct { char what[48]; Seg seg[MAXSEG]; int nseg, t, len, attack, guard, absolute, charge_hold; const Move *mv; } Plan;
typedef struct {
    int playing, was_cpu, control;         /* what it changed, to put back */
    uint32_t w, frame, rng, nhist;
    Fighter hist[HIST];
    Plan plan;
    int jump_seen, will_meet;              /* what it decided about the jump it sees */
    int threat, will_guard, combo, air_done, back, down, cool_shot;      /* back/down: frames each has been held */
    uint32_t opp_t0; int opp_busy; const Move *opp_move; int opp_seen, last_type;
    int last_y, hp[2], dealt, taken;
    int16_t luck[96]; const Move *tried; uint32_t tried_at;   /* how each move has gone against this opponent, and the last one tried */
    char said[64];
} Bot;
static Bot s_bot[2];

static const char *const NAME[48] = { "Ryu","Ken","Chun-Li","Guile","Zangief","Dhalsim","E.Honda","Blanka","Vega","Sagat","M.Bison","Sakura","Cammy",
    "Akuma","Morrigan","Evil Ryu","Kyo","Iori","Terry","Ryo","Mai","Kim","Geese","Yamazaki","Raiden","Rugal","Vice","Benimaru","Yuri","King","Nakoruru",
    "Orochi Iori","Balrog","Dan","Joe","Eagle","Maki","Kyosuke","Athena","Chang","Todo","Rock","Hibiki","Haohmaru","Yun","Shin Akuma","God Rugal","Rolento" };
const char *cvs2_fighter_name(int t) { return t >= 0 && t < 48 ? NAME[t] : "?"; }
static const char *who(int t) { return t >= 0 && t < 48 ? NAME[t] : "?"; }

#include "cvs2_bot_learn.inc"

static uint32_t rnd(Bot *b) { b->rng = b->rng * 1103515245u + 12345u; return b->rng >> 8; }
static int chance(Bot *b, int pc) { return (int)(rnd(b) % 100) < pc; }
static int react(void) { int f = (s_level < 6 ? 16 + (6 - s_level) * 5 : 28 - s_level * 2) + s_set[SET_REACT].v; return f < 6 ? 6 : f > 55 ? 55 : f; }     /* 41 frames at 1, 16 at 6, 8 at 10 */
static const Fighter *ago(const Bot *b, int n) { return &b->hist[(b->nhist - 1 - (uint32_t)n) % HIST]; }

static uint16_t mirror(uint16_t k, int right)
{ return right ? k : (uint16_t)((k & ~(K_L | K_R)) | ((k & K_L) ? K_R : 0) | ((k & K_R) ? K_L : 0)); }

static void say(Bot *b, const Fighter *me, const Fighter *op, const char *s)
{
    if (!strcmp(b->said, s)) return;
    snprintf(b->said, sizeof b->said, "%s", s);
    if (s_log) { fprintf(s_log, "%6u P%d hp %3d %3d  dist %3d y %3d %3d  %s\n", b->frame, (int)(b - s_bot) + 1, me->hp / 100, op->hp / 100, abs(op->x - me->x), me->y, op->y, s); }
}
/* bits facing right (back is K_L) */
static void hold(Bot *b, const char *what, uint16_t bits, int frames)
{
    memset(&b->plan, 0, sizeof b->plan);
    snprintf(b->plan.what, sizeof b->plan.what, "%s", what);
    b->plan.nseg = 1; b->plan.seg[0].to = (int16_t)frames; b->plan.seg[0].bits = bits; b->plan.len = frames;
}
static int charged(const Bot *b, const Move *m)
{ return !m->charge || (m->seq[0] == '4' ? b->back : m->seq[0] == '2' ? b->down : b->back < b->down ? b->back : b->down) >= m->charge - 2; }
static void start(Bot *b, const char *why, const Move *m, int quick)
{
    int i, skip = m->charge && charged(b, m);
    memset(&b->plan, 0, sizeof b->plan);
    b->plan.nseg = seq_parse(m->seq, b->plan.seg, quick, skip);
    b->plan.len = b->plan.nseg ? b->plan.seg[b->plan.nseg - 1].to : 0;
    b->plan.attack = 1; b->plan.mv = m; b->tried = m; b->tried_at = b->frame; 
    if (m->kind == MK_NORMAL && m->name[0] == '2') {      /* down-back is as good as down, and keeps a charge */
        for (i = 0; i < b->plan.nseg; i++) b->plan.seg[i].bits |= K_L;
        b->plan.charge_hold = 1;
    }
    snprintf(b->plan.what, sizeof b->plan.what, "%s %s", why, m->name);
}

static int can_pay(const Fighter *f, const Move *m)
{
    int level = m->level;                                /* the super's level: 0 to 2 */
    if (m->kind != MK_SUPER) return 1;
    switch (f->groove) {
    case 0: return f->gauge >= 56 * (level + 1);
    case 1: return f->gauge >= 72 && level == 0;
    case 2: return f->gauge >= 192;
    case 3: return f->powerup || f->hp * 5 <= f->hpmax;
    case 4: return f->gauge >= 72 && (level == 0 || f->powerup);
    case 5: return f->powerup != 0;
    }
    return 0;
}
/* a move that keeps getting it hit is chosen less, one that lands a little more */
static void learn(Bot *b, int type, int by)
{
    int n; const Move *l = moves_of(type, &n); int i = b->tried ? (int)(b->tried - l) : -1;
    if (i >= 0 && i < n && i < 96) { int v = b->luck[i] + by; b->luck[i] = (int16_t)(v < -360 ? -360 : v > 90 ? 90 : v); }
    b->tried = NULL;
}
static int index_of(int type, const Move *m) { int n; const Move *l = moves_of(type, &n); return m && l && m >= l && m < l + n ? (int)(m - l) : -1; }
static int is_grab(const Move *m) { return m->kind == MK_THROW || (m->stand == G_HIT && m->crouch == G_HIT); }   /* no guard helps */
static int eff(const Bot *b, const Move *m) { return m->startup - (m->charge && charged(b, m) ? m->charge : 0); }

/* a move takes longer to get to someone further away: from its startup close by to far_t at the end of its reach */
static int arrive(const Bot *b, const Move *m, int dist)
{
    int st = eff(b, m), far_ = m->far_t - (st < m->startup ? m->charge : 0);
    if (m->reach <= m->reach_min || far_ <= st || dist <= m->reach_min) return st;
    return dist >= m->reach ? far_ : st + (far_ - st) * (dist - m->reach_min) / (m->reach - m->reach_min);
}
static int poke_reach(int type)                         /* how far its quick normals reach */
{
    int n, i, far_ = 0; const Move *q = moves_of(type, &n);
    for (i = 0; i < n; i++, q++) if (q->kind == MK_NORMAL && q->startup >= 0 && q->startup <= 8 && q->reach > far_) far_ = q->reach;
    return far_;
}
/* the best move from here, or NULL; fast: must land within that many frames (0: any) */
enum { P_SUPER = 1, P_NOTHROW = 2, P_ANTIAIR = 4, P_SAFE = 8, P_NOLONG = 16, P_CHARGED = 32 };
static const Move *pick(Bot *b, const Fighter *me, const Fighter *op, int dist, int fast, int flags)
{
    int its = fast ? 0 : poke_reach(op->type), shot_ok = chance(b, 20), n, i, best = -1000000; const Move *m = moves_of(me->type, &n), *r = NULL;
    for (i = 0; i < n; i++, m++) {
        int s, st = arrive(b, m, dist);
        if (m->startup < 0 || m->kind == MK_MOVE || m->kind == MK_AIR) continue;
        if (m->kind == MK_SUPER && (!(flags & P_SUPER) || !can_pay(me, m))) continue;
        if (is_grab(m) && ((flags & P_NOTHROW) || op->jump || op->r1 == R1_HIT)) continue;
        if (m->charge ? !charged(b, m) : (flags & P_CHARGED)) continue;
        if (dist > m->reach - (m->reach < 250 ? 8 : 0) || dist < m->reach_min - 25) continue;
        if (fast && st > fast) continue;
        if ((flags & P_SAFE) && !is_grab(m) && !(m->reach >= 250 && dist > 170) && m->adv_block != ADV_NONE && m->adv_block < (m->charge ? -22 : m->kind == MK_NORMAL ? -7 : -10)) continue;
        if (flags & P_SAFE) {                              /* nothing forces it to attack: rather nothing than these */
            if (i < 96 && b->luck[i] <= -180) continue;
            if (m->reach >= 250 && m->kind == MK_SPECIAL && !is_grab(m) && dist > 80 && dist < 225 && op->r1 != R1_HIT && !shot_ok) continue;
        }
        if ((flags & P_NOLONG) && !is_grab(m) && m->duration - (m->charge && charged(b, m) ? m->charge : 0) > 60 && dist < 160) continue;
        if ((flags & P_ANTIAIR) && m->rise <= 20 && (op->y > 80 || dist < 25)) continue;
        s = m->damage * 25 - st * 6 - (is_grab(m) ? 60 : m->duration) * 2;
        if (m->adv_block != ADV_NONE) s += (m->adv_block < -30 ? -30 : m->adv_block) * 8;
        if (!is_grab(m) && (m->stand == G_HIT || m->crouch == G_HIT)) s += 60;            /* a low or an overhead */
        if (!fast && !(flags & P_ANTIAIR) && !is_grab(m) && st > 6 && dist < its + 25) s -= (st - 6) * 14;    /* a slow one in its reach gets beaten */
        if ((flags & P_SAFE) && m == b->tried && b->frame - b->tried_at < 150) s -= 220;   /* not the same one again, it is waited for */
        if (i < 96) s += b->luck[i];
        s += ln_points(me->type, fast || (flags & P_ANTIAIR) ? LC_PUNISH : LC_ATTACK, dist, i);
        if (m->reach >= 250 && dist > 225) s += 150;                       /* from there, a shot; nearer it is jumped */
        else if (!fast && !(flags & P_ANTIAIR) && m->reach >= 250 && m->kind == MK_SPECIAL && dist > 80 && !op->attack) s -= 110;
        if (flags & P_ANTIAIR) s += m->rise > 20 ? 200 + m->rise : (m->kind == MK_NORMAL && m->name[0] == '2' && strchr(m->seq, 'c')) ? 150 : -200;
        s += (int)(rnd(b) % (unsigned)(420 - s_level * 25));
        if (s > best) { best = s; r = m; }
    }
    return r;
}
/* against a jump: the move that meets it where it will be when the move comes out, from its flight so far */
static const Move *meet_jump(Bot *b, const Fighter *me, const Fighter *op, int *land)
{
    int n, i, best = -100000, t, y0 = op->y, y1 = ago(b, 2)->y, y2 = ago(b, 4)->y, x1 = ago(b, 4)->x;
    int side = op->x >= me->x ? 1 : -1; const Move *m = moves_of(me->type, &n), *r = NULL;
    *land = 99;
    if (b->nhist < 6 || !ago(b, 4)->jump) return NULL;
#define HIGH(t) (y0 + ((y0 - y1) * 2 + (y0 - 2 * y1 + y2)) * (t) / 4 + (y0 - 2 * y1 + y2) * (t) * (t) / 8)
#define FAR_(t) (((op->x - me->x) + (op->x - x1) * (t) / 4) * side)
    for (t = 1; t < 60; t++) if (HIGH(t) <= 0) { *land = t; break; }
    for (i = 0; i < n; i++, m++) {
        int st = eff(b, m), h, d, s;
        if (st < 3 || st > 16 || st >= *land || is_grab(m) || m->kind == MK_MOVE || m->kind == MK_AIR || m->kind == MK_SUPER) continue;
        if (m->kind == MK_SPECIAL && m->rise <= 20) continue;
        if (m->kind == MK_NORMAL && strcmp(m->name, "2c") && strcmp(m->name, "c") && strcmp(m->name, "z") && strcmp(m->name, "2b") && strcmp(m->name, "b")) continue;
        h = HIGH(st + 1); d = FAR_(st + 1);
        if (h < 8 || h > (m->rise > 20 ? 70 : 52) || d < -5 || d > m->reach - 10) continue;
        s = m->damage * 20 + (m->rise > 20 ? 160 : !strcmp(m->name, "2c") ? 120 : 0) + (i < 96 ? b->luck[i] : 0) + ln_points(me->type, LC_PUNISH, abs(op->x - me->x), i) + (int)(rnd(b) % 80);
        if (s > best) { best = s; r = m; }
    }
#undef HIGH
#undef FAR_
    return r;
}
/* a normal of this character that its library knows a cancel for, else the best fast one */
static const Move *starter(Bot *b, const Fighter *me, int dist, int fast)
{
    int n, i, best = 0; const Combo *c = combos_of(me->type, &n); const Move *r = NULL;
    for (i = 0; i < n; i++) {
        const Move *m = move_named(me->type, c[i].first), *t = move_named(me->type, c[i].then);
        int s;
        if (!m || !t || dist > m->reach - 8 || (fast && arrive(b, m, dist) > fast) || !can_pay(me, t) || (t->charge && !charged(b, t))) continue;
        s = c[i].damage * 10 + (int)(rnd(b) % (unsigned)(600 - s_level * 40)) + ln_points(me->type, LC_ATTACK, dist, index_of(me->type, m)) / 2;
        if (s < 1) s = 1;
        if (s > best) { best = s; r = m; }
    }
    return r;
}
static const Move *cancel_into(Bot *b, const Fighter *me, const Move *from)
{
    int n, i, best = -1; const Combo *c = combos_of(me->type, &n); const Move *r = NULL;
    for (i = 0; i < n; i++) if (!strcmp(c[i].first, from->name)) {
        const Move *t = move_named(me->type, c[i].then); int s;
        if (!t || !can_pay(me, t) || (t->charge && !charged(b, t))) continue;
        s = c[i].damage * 10 + (int)(rnd(b) % (unsigned)(300 - s_level * 20)) + ln_points(me->type, LC_COMBO, 0, index_of(me->type, t)) / 2;
        if (s < 0) s = 0;
        if (s > best) { best = s; r = t; }
    }
    return r;
}
static const Move *kind_of(const Fighter *f)            /* the move it is doing, from the library */
{
    int n, i; const Move *m = moves_of(f->type, &n), *alike = NULL;
    for (i = 0; i < n; i++, m++) {
        if (m->startup < 0 || m->r2 != f->r2 || m->kind == MK_THROW) continue;
        if (f->r2 == R2_NORMAL) { if (m->status == f->status && m->level == f->level && m->kick == f->kick) return m; }
        else if (m->special == f->special) { if (m->level == f->level) return m; alike = m; }
    }
    return alike;
}
static void watch(Bot *b, const Fighter *op)
{
    int busy = f_attacking(op);
    if (busy && !b->opp_busy) { b->opp_t0 = b->frame; b->opp_seen = 0; b->opp_move = NULL; }
    if (busy && !b->opp_seen && b->frame > b->opp_t0) { b->opp_seen = 1; b->opp_move = kind_of(op); }
    if (busy && b->opp_busy && op->r2 >= R2_SPECIAL && ago(b, 1)->r2 == R2_NORMAL) { b->opp_t0 = b->frame; b->opp_move = kind_of(op); }
    b->opp_busy = busy;
}
static const Move *noticed(const Bot *b)
{ return b->opp_move && b->frame >= b->opp_t0 + 1 + (uint32_t)react() ? b->opp_move : NULL; }

/* is something about to reach it? */
static int threatened(const Bot *b, const Fighter *old, const Fighter *now, int dist)
{
    const Move *om = noticed(b); int t = (int)(b->frame - b->opp_t0);
    if (om) {
        int st = om->startup - om->charge, far_t = om->far_t - om->charge, until;
        if (dist > om->reach + 30) return 0;
        until = om->reach >= 200 && om->reach > om->reach_min ? st + (far_t - st) * (dist - om->reach_min) / (om->reach - om->reach_min) + 24
                                                               : (om->duration - om->charge) * 2 / 3;
        if (until < st + 8) until = st + 8;
        if (t <= until) return 1;
    }
    if (f_attacking(old) && dist < (old->r2 >= R2_SPECIAL ? 300 : 130) && f_attacking(now)) return 1;
    return old->jump && now->jump && now->y > 0 && dist < 130 && now->y < ago(b, 1)->y;       /* coming down on it */
}

static void think(Bot *b, const Fighter *me, const Fighter *op)
{
    const Fighter *old = ago(b, react()); Plan *p = &b->plan; const Move *m, *om;
    int dist = abs(op->x - me->x), odist = abs(old->x - me->x), n, i, threat;
    char t[64];

    if (b->nhist <= (uint32_t)react() + 2) return;
    threat = threatened(b, old, op, dist);
    if (threat && !b->threat) { b->will_guard = chance(b, 15 + s_level * 10 + s_set[SET_GUARD].v + ln_guard_adj(me->type, dist)); ln_guard(me->type, dist, b->will_guard); }     /* once for each thing it notices */
    b->threat = threat;
    threat = threat && b->will_guard;

    /* an attack that met the opponent: go on into what the library says combines */
    if (p->attack && p->mv && p->mv->kind == MK_NORMAL && me->r1 == R1_FREE && me->r2 == R2_NORMAL && me->hit == 1 && b->combo == 0) {
        b->combo = 1;
        if (f_hurt(op) ? chance(b, 5 + s_level * 11) : chance(b, s_level * 2)) {
            m = cancel_into(b, me, p->mv);
            if (m && (f_hurt(op) || m->adv_block > -8)) { start(b, f_hurt(op) ? "combo:" : "pressure:", m, 1); ln_move(me->type, LC_COMBO, 0, index_of(me->type, m)); say(b, me, op, p->what); return; }
        }
    }
    if (p->nseg && p->t < p->len) {                       /* carrying something out */
        if (!(threat && !p->guard && !p->attack && f_free(me))) return;
    }
    if (me->r1 == R1_FREE && me->jump && me->r2 < R2_SPECIAL) {                  /* in the air: one attack on the way down */
        if (!b->air_done && dist < 120 && me->y < 70 && b->last_y >= me->y) {
            const Move *best = NULL; int bs = -10000;
            for (m = moves_of(me->type, &n), i = 0; i < n; i++, m++)
                if (m->kind == MK_AIR && m->name[2] == 0) { int s = (m->startup < 0 ? 6 : m->damage) * 10 + (int)(rnd(b) % 200); if (s > bs) { bs = s; best = m; } }
            b->air_done = 1;
            if (best) {
                Seg sg[MAXSEG]; int k = seq_parse(best->seq, sg, 0, 0);
                snprintf(t, sizeof t, "air attack %s", best->name);
                hold(b, t, sg[k - 1].bits, 3); say(b, me, op, t);
            }
        }
        b->last_y = me->y;
        return;
    }
    b->last_y = 0; b->air_done = 0;
    if (me->r1 == R1_HIT || me->r1 == R1_THROWN || me->r1 == R1_BEATEN) {        /* guard as soon as it can, down-back */
        b->combo = 0;
        hold(b, f_blocked(me) ? "blocking" : "hurt", (uint16_t)(K_L | (old->jump && f_blocked(me) ? 0 : K_D)), 2);
        if (!f_blocked(me)) say(b, me, op, "hurt");
        return;
    }
    if (!f_free(me)) { p->nseg = 0; return; }
    b->combo = 0;
    om = noticed(b);

    /* a jump it has seen coming at it: met in the air, or at least guarded */
    if (old->jump && op->jump && op->y > 0 && dist < 190 && !f_hurt(op)) {
        int land;
        if (b->jump_seen != 1) b->jump_seen = 1, b->will_meet = chance(b, 20 + s_level * 8 + s_set[SET_ANTIAIR].v);
        m = b->will_meet ? meet_jump(b, me, op, &land) : NULL;
        if (m) { start(b, "anti-air", m, 1); ln_move(me->type, LC_PUNISH, dist, index_of(me->type, m)); say(b, me, op, p->what); return; }
        if (b->will_meet && !threat && dist < 150 && op->y < ago(b, 2)->y) { hold(b, "let it land", K_L, 2); say(b, me, op, b->plan.what); return; }
    }
    if (!op->jump) b->jump_seen = 0;
    if (threat) {
        int high = (old->jump && op->jump) || (om && om->crouch == G_HIT && om->stand == G_BLOCK);
        hold(b, high ? "guard high" : "guard low", (uint16_t)(K_L | (high ? 0 : K_D)), high ? 4 : 6);
        b->plan.guard = 1;
        snprintf(t, sizeof t, "%s%s%s", b->plan.what, om ? " vs " : "", om ? om->name : ""); say(b, me, op, t);
        return;
    }
    if (!moves_of(me->type, &n)) { hold(b, "walk", K_R, 12); say(b, me, op, "no moves known"); return; }

    /* its shot is still on the way: over it, or guarded, but nothing of its own into it */
    if (om && om->reach >= 250 && om->kind != MK_NORMAL && b->threat && dist > 60) {
        if (dist > 110 && dist < 260 && b->frame - b->opp_t0 < 34 && chance(b, 3 + s_level)) { hold(b, "jump the shot", K_U | K_R, 4); say(b, me, op, b->plan.what); return; }
        hold(b, "guard the shot", K_L | K_D, 3); say(b, me, op, b->plan.what); return;
    }
    /* it is open: a known move with time left, or stuck recovering close by */
    if (f_attacking(op) && op->y == 0 && b->frame > b->opp_t0 + (uint32_t)(react() / 2)) {
        int left = b->opp_move ? b->opp_move->duration - b->opp_move->charge - (int)(b->frame - b->opp_t0) : 8;
        if (left > 3 && chance(b, 6 + s_level * 10 + s_set[SET_PUNISH].v)) {
            m = starter(b, me, dist, left - 1);
            if (!m || chance(b, 35)) { const Move *q = pick(b, me, op, dist, left - 1, P_NOTHROW | P_SUPER); if (q) m = q; }
            if (m) { start(b, "punish:", m, 1); ln_move(me->type, LC_PUNISH, dist, index_of(me->type, m)); say(b, me, op, p->what); return; }
        }
    }
    /* a shot from afar: over it now and then */
    if (om && om->reach >= 250 && odist > 130 && odist < 260 && b->frame - b->opp_t0 < 26 && chance(b, 12 + s_level * 2)) {
        hold(b, "jump the shot", K_U | K_R, 4); say(b, me, op, b->plan.what); return;
    }
    if (b->cool_shot > 0) b->cool_shot -= 1;
    if (op->r1 == R1_HIT && !f_blocked(op) && op->y > 0) {        /* knocked away: walk after it, don't swing at it */
        if (dist > 90) { hold(b, "follow", K_R, 6); say(b, me, op, "follow"); return; }
        hold(b, "wait for it to get up", K_L | K_D, 6); say(b, me, op, b->plan.what); return;
    }
    if (!chance(b, 8 + s_level * 13 / 2 + (b->down >= 60 ? 20 : 0) + s_set[SET_ATTACK].v + ln_act_adj(me->type, dist))) ln_act(me->type, dist, 1);
    else {
        ln_act(me->type, dist, 0);
        if (dist < 52 && chance(b, f_blocked(op) || old->r2 == R2_GUARD || old->crouch ? 45 : 20)) {         /* it guards: throw it */
            for (m = moves_of(me->type, &n), i = 0; i < n; i++, m++) if (m->kind == MK_THROW && chance(b, 60)) { start(b, "throw", m, 0); say(b, me, op, p->what); return; }
        }
        m = dist < 90 && chance(b, 55) ? starter(b, me, dist, 9) : NULL;
        if (!m && b->down >= 60 && dist > 60) m = pick(b, me, op, dist, 0, P_SAFE | P_CHARGED);
        if (!m) m = pick(b, me, op, dist, 0, P_SAFE | P_NOLONG | (chance(b, 6) ? P_SUPER : 0));
        if (m && m->reach >= 250 && dist > 150) { if (b->cool_shot > 0) m = NULL; else b->cool_shot = 3 + (int)(rnd(b) % 8); }
        if (m) { start(b, "attack:", m, 0); ln_move(me->type, LC_ATTACK, dist, index_of(me->type, m)); say(b, me, op, p->what); return; }
    }
    if (f_attacking(op) && dist > 80) { hold(b, "wait out its attack", K_L | K_D, 5); say(b, me, op, b->plan.what); return; }
    {
        const Move *q = moves_of(me->type, &n); int mine = 0, its = 0, charges = 0, frames;
        for (i = 0; i < n; i++, q++) {
            if (q->kind == MK_NORMAL && q->startup >= 0 && q->startup <= 9 && q->reach > mine) mine = q->reach;
            if (q->charge && q->kind == MK_SPECIAL) charges++;
        }
        its = poke_reach(op->type);
        if (charges >= 4 && b->down < 62 && dist > 70 && chance(b, 55)) { hold(b, "charge", K_L | K_D, 20 + (int)(rnd(b) % 24)); say(b, me, op, "charge"); return; }
        if (dist > 220 && chance(b, 25)) {
            for (q = moves_of(me->type, &n), i = 0; i < n; i++, q++)
                if (q->kind == MK_MOVE && q->dx > 30) { start(b, "dash", q, 0); b->plan.attack = 0; say(b, me, op, "dash in"); return; }
        }
        if (dist > 95 && dist < 190 && !op->jump && chance(b, 7 + (its > mine ? 6 : 0) + s_set[SET_JUMP].v)) { hold(b, "jump in", K_U | K_R, 4); say(b, me, op, "jump in"); return; }
        if (dist > (mine > 60 ? mine - 10 : 60) && chance(b, 78)) {
            frames = (dist - mine + 10) / 3; if (frames < 3) frames = 3; if (frames > 10) frames = 10;
            if (its > mine && dist - frames * 3 < its && dist > mine && chance(b, 30 + s_level * 4)) {
                hold(b, "wait at its reach", chance(b, 50) ? K_L : K_L | K_D, 5 + (int)(rnd(b) % 9)); say(b, me, op, b->plan.what); return;
            }
            hold(b, "walk in", K_R, frames); say(b, me, op, "walk in"); return;
        }
        if (dist < 60 && chance(b, 25)) { hold(b, "back off", K_L, 8); say(b, me, op, "back off"); return; }
        hold(b, "wait", (uint16_t)(K_L | (chance(b, 70) ? K_D : 0)), 4 + (int)(rnd(b) % 9)); say(b, me, op, "wait");
    }
}

static uint16_t bot_input(Bot *b, uint32_t w)
{
    Fighter me, op; int i; uint16_t in = 0; uint32_t o = *(uint32_t *)GP(w + F_OPPONENT);
    fighter_read(w, &me);
    if (!o) return 0;
    fighter_read(o, &op);
    if (me.r0 != 1 || me.r1 == R1_ENTRANCE || me.r1 == R1_WIN || op.r0 != 1) {
        if (s_log && b->nhist > 60 && (me.r1 == R1_WIN || op.r1 == R1_WIN))
            { fprintf(s_log, "%6u P%d ROUND %s %s %d - %s %d\n", b->frame, (int)(b - s_bot) + 1, me.r1 == R1_WIN ? "won" : "lost", who(me.type), me.hp / 100, who(op.type), op.hp / 100); fflush(s_log); }
        if (b->nhist) ln_flush();
        b->nhist = 0; b->plan.nseg = 0; b->back = b->down = 0; b->opp_busy = 0; b->opp_move = NULL; b->frame++;
        return 0;
    }
    if (b->last_type != (me.type << 8 | op.type)) {
        b->last_type = me.type << 8 | op.type; b->nhist = 0; b->tried = NULL; memset(b->luck, 0, sizeof b->luck);
        b->rng = 0x9E3779B9u ^ (uint32_t)(b - s_bot) * 7919u ^ s_seed * 2654435761u;
        if (s_log) fprintf(s_log, "%6u P%d plays %s against %s, level %d, groove %d\n", b->frame, (int)(b - s_bot) + 1, who(me.type), who(op.type), s_level, me.groove);
    }
    if (b->nhist && b->tried) {
        int since = (int)(b->frame - b->tried_at), took = b->tried->duration;
        if (me.r1 == R1_HIT && !f_blocked(&me)) learn(b, me.type, since < took + 30 ? -90 : 0);       /* the answer to a guarded move comes just after it */
        else if (op.hp < b->hp[1]) learn(b, me.type, 30);
        else if (since > took + 45) learn(b, me.type, -15);
    }
    if (b->frame % 300 == 0) for (i = 0; i < 96; i++) if (b->luck[i] < 0) b->luck[i] += b->luck[i] > -10 ? -b->luck[i] : 10;     /* and is tried again in time */
    if (b->nhist) { if (op.hp < b->hp[1]) b->dealt += b->hp[1] - op.hp; if (me.hp < b->hp[0]) b->taken += b->hp[0] - me.hp; }
    b->hp[0] = me.hp; b->hp[1] = op.hp;
    if (s_ln_on) { s_ln_hp[0] = me.hp / 100; s_ln_hp[1] = op.hp / 100; s_ln_frame++; ln_settle(0); }
    b->hist[b->nhist++ % HIST] = op;
    b->frame++;
    if (b->nhist > 1) watch(b, &op);
    think(b, &me, &op);
    if (b->plan.nseg) {
        if (b->plan.t < b->plan.len) {
            for (i = 0; i < b->plan.nseg; i++) if (b->plan.t < b->plan.seg[i].to) { in = b->plan.seg[i].bits; break; }
            b->plan.t++;
        } else if (b->plan.charge_hold) in = K_L | K_D;
    } else in = K_L | K_D;                                 /* between things: guard, and charge */
    b->back = (in & K_L) ? b->back + 1 : 0;
    b->down = (in & K_D) ? b->down + 1 : 0;
    if (s_log && b->frame % 120 == 0) { fprintf(s_log, "%6u P%d HP %d %d dealt %d taken %d\n", b->frame, (int)(b - s_bot) + 1, me.hp / 100, op.hp / 100, b->dealt / 100, b->taken / 100); fflush(s_log); }
    return mirror(in, me.right);
}

#include "cvs2_bot_lab.inc"

extern int cvs2_unlock_on(void);                       /* src/cvs2_unlock.c */
static void note(void)
{
    if (s_bot[0].playing || s_bot[1].playing)
        _snwprintf(s_note, 95, L"Bot level %d plays %ls", s_level, s_bot[0].playing && s_bot[1].playing ? L"both sides" : s_bot[0].playing ? L"player 1" : L"player 2");
    else if (s_on) _snwprintf(s_note, 95, L"Bot on, level %d", s_level);
    else s_note[0] = 0;
    if (cvs2_unlock_on()) { size_t n = wcslen(s_note); _snwprintf(s_note + n, 95 - n, L"%lsAll unlocked (F9)", n ? L", " : L""); }
    xbox_fb_title_note = s_note;
}
void cvs2_note_refresh(void) { note(); }

/* The hook round the game's input routine (scripts/patch_gen.py): called for player 1, then player 2, once each frame of
 * a fight. Between pre and post the routine reads the bot's keys from the side's pad word; nothing else ever sees them. */
static uint16_t s_keep; static uint8_t *s_word;
static uint16_t s_labin[2];
/* EO-ISM (the game's default controls) moves with the left stick and ignores the d-pad in a fight. For what sends only a d-pad, the arrow
 * keys and the touch stick: bit 0, a person here fights with EO-ISM now, so the left stick must go along; bit 1, it is this player. */
static volatile uint8_t s_ism[2];                       /* 0 the CPU or the bot, 1 AC-ISM, 2 EO-ISM */
static volatile DWORD s_ism_at;
int cvs2_eo_fight(void)
{
    extern int cvs2_net_seat(void);
    int seat = cvs2_net_seat(), me = seat == 0 || seat == 1 ? seat : !s_ism[0];
    if (!s_ism_at || (int32_t)(GetTickCount() - s_ism_at) > 300) return 0;      /* signed: the mark is odd, so it can be a millisecond ahead */
    return s_ism[me] == 2 ? 3 : seat < 0 && (s_ism[0] == 2 || s_ism[1] == 2);
}
/* This player fights with AC-ISM now, and no pause menu is up: the buttons are Button Config's (cvs2_settings.c). */
static int fight_ism(int want)
{
    extern int cvs2_net_seat(void);
    int seat = cvs2_net_seat(), me = seat == 0 || seat == 1 ? seat : !s_ism[0];
    if (!s_ism_at || (int32_t)(GetTickCount() - s_ism_at) > 300) return 0;
#ifdef CVS2_NET_HOOKS
    if (GP(0x5DD460u)[0] == 1 || GP(0x5DD460u)[0] == 2) return 0;
#endif
    return s_ism[me] == want;
}
int cvs2_ac_fight(void) { return fight_ism(1); }
int cvs2_eo_mine(void) { return fight_ism(2); }
void cvs2_bot_pre(uint32_t w)
{
    int side = *GP(w + F_SIDE) & 1; Bot *b = &s_bot[side]; uint8_t *f = GP(w); uint16_t in; int play;
    uint32_t o = *(uint32_t *)(f + F_OPPONENT);
    s_word = NULL;
    s_ism[side] = f[F_CPU] || b->playing || cvs2_replay_on() ? 0 : f[F_CONTROL] == 1 ? 2 : 1; s_ism_at = GetTickCount() | 1;
    if (cvs2_replay_on()) {                                   /* the match as it was: the bot's keys only where it played */
        if (!cvs2_replay_fighter(w, side, &in)) return;
        play = 1;
    } else if (s_lab_dir[0]) {
        if (side == 0 && o) lab_frame(w, o, s_labin);
        play = 1; in = s_labin[side];
        f[F_CPU] = 0; f[F_CONTROL] = 0;
    } else {
        if (s_cpu == side + 1) f[F_CPU] = 1;                /* tests: Training's dummy played by the game's CPU */
        if (f[F_CPU]) b->was_cpu = 1;
        { extern int cvs2_net_shared(void), cvs2_live_busy(void); play = s_on && o && !cvs2_net_shared() && !cvs2_live_busy(); }   /* it writes to the fighters: the other PC would not know */
        if (play) {
            if (s_want >= 0) play = s_want == 2 || s_want == side;
            else {
                int mine = f[F_CPU] || (b->playing && b->was_cpu), its = GP(o)[F_CPU] || (s_bot[!side].playing && s_bot[!side].was_cpu);
                play = mine ? !its : (side == 1 && !its);         /* both the CPU's: the game's own demonstration */
            }
        }
        if (!play) {
            if (b->playing) { b->playing = 0; if (b->was_cpu) f[F_CPU] = 1; f[F_CONTROL] = (uint8_t)b->control; note(); }
            b->was_cpu = 0;
            return;
        }
        if (!b->playing) { b->playing = 1; b->control = f[F_CONTROL]; b->nhist = 0; b->last_type = -1; note(); if (s_hz) { xbox_set_vblank_hz(s_hz); cvs2_no_draw = getenv("CVS2_BOT_NODRAW") != NULL; } }
        f[F_CPU] = 0; f[F_CONTROL] = 0;
        in = bot_input(b, w);
        cvs2_replay_bot(w, side, in);
    }
    s_word = GP(*(uint32_t *)(f + F_PAD));
    s_keep = *(uint16_t *)s_word;
    *(uint16_t *)s_word = in;
    cvs2_replay_keys(w, side);
}
void cvs2_bot_post(void) { extern void cvs2_net_fighter(void); cvs2_net_fighter(); if (s_word) { *(uint16_t *)s_word = s_keep; s_word = NULL; } }

/* At the select screen: the way to the character it wants, a step at a time, then A. The game's table (12 across) says where each one is and
 * 0x6468A6 which one the cursor is on. One it cannot get to (not unlocked) it gives up after a while and takes the one it is on.
 * CVS2_BOT_CHARS=<numbers, commas>: those it picks from; none: any. */
static int s_goal = -1;
/* The press that starts the shortest way from cell a to a cell with that character, 0 for none. The table holds the grid turned by 45
 * degrees: right and left go one across and one down or up in it, up and down one across. Where that cell is taken or missing the game tries
 * others, by rules of its own: s_went keeps where each press really led (cell + 1), and the way is found with that. */
static uint8_t s_went[144][4];
static uint32_t way(const uint8_t *g, int a, int goal)
{
    static const struct { int by; uint32_t key; } GO[4] = { { 13, 8 }, { -13, 4 }, { 1, 1 }, { -1, 2 } };
    uint32_t first[144] = { 0 }; uint8_t q[144]; int n = 0, k = 0, i;
    if (a < 0 || a >= 144) return 0;
    q[n++] = (uint8_t)a; first[a] = 0x10u;
    while (k < n) {
        int c = q[k++];
        if (g[c] == goal) return c == a ? 0 : first[c];
        for (i = 0; i < 4; i++) { int d = s_went[c][i] ? s_went[c][i] - 1 : c + GO[i].by; if (d >= 0 && d < 144 && g[d] < 52 && !first[d]) { first[d] = c == a ? GO[i].key : first[c]; q[n++] = (uint8_t)d; } }
    }
    return 0;
}
static uint32_t choose(int side, uint32_t *rng)
{
    static int wait, all, still, last, lkey, press, tap, taps; static uint32_t key;
    const uint8_t *g = GP(0x2B22A8u), *cur = GP(0x6468AEu) + 2 * side; int now = GP(0x6468A6u)[side], a = cur[1] * 12 + cur[0];
    *rng = *rng * 1664525u + 1013904223u;
    if (s_goal < 0) {
        const char *e = getenv("CVS2_BOT_CHARS"); int set[48], n = 0;
        while (e && *e && n < 48) { char *q; long v = strtol(e, &q, 10); if (q == e) break; if (v >= 0 && v < 48) set[n++] = (int)v; e = *q ? q + 1 : q; }
        s_goal = n ? set[(*rng >> 16) % (unsigned)n] : (int)((*rng >> 16) % 48); wait = 30; all = press = still = tap = taps = 0; key = 0; last = -1; memset(s_went, 0, sizeof s_went);
    }
    if (press) { if (--press == 0) s_goal = -1; return press > 12 ? 0x10u : 0; }     /* A for 3 frames, then the next one, if there is one */
    if (wait > 0) { wait--; return 0; }
    all++;
    if (now == s_goal || all > 900) {                    /* online a press shows some frames later: is the cursor still there with the stick let go? */
        if (key) { key = 0; wait = 12; last = -1; return 0; }
        if (s_log) fprintf(s_log, "choosing: %s for %s after %d frames\n", who(now < 48 ? now : 0), who(s_goal), all);
        press = 15; return 0x10u;
    }
    /* The cursor glides: a direction held adds up inside a cell, and after about 11 frames it is in the next one. So hold it until then. */
    if (a != last || ++still > 45) {
        if (key && last >= 0 && a < 144) s_went[last][lkey] = (uint8_t)(a + 1);
        key = way(g, a, s_goal);
        if (!key) { key = 1u << (*rng >> 20 & 3); memset(s_went, 0, sizeof s_went); }     /* knows no way: any, and learns anew */
        lkey = key == 8 ? 0 : key == 4 ? 1 : key == 1 ? 2 : 3; last = a; still = 0;
        {   /* one at the edge: online the stick is let go some frames too late, and the cursor has gone round to the other side by then. So a tap, then a
             * look; each a frame longer until it is there. */
            static const int BY[4] = { 13, -13, 1, -1 }; int to = a + BY[lkey], over = to + BY[lkey];
            tap = to >= 0 && to < 144 && g[to] == s_goal && !(over >= 0 && over < 144 && g[over] < 52) ? 6 + taps++ % 10 : 0;
        }
        if (s_log) fprintf(s_log, "choosing: wants %s, on %d at %d,%d, holds %u\n", who(s_goal), now, cur[0], cur[1], key);
    }
    if (tap && --tap == 0) { uint32_t k = key; key = 0; wait = 14; last = -1; return k; }
    return key;
}

/* In a room's match (a server's bot, or CVS2_BOT_NET=1) it plays this PC's player with a pad, as a person would: buttons for the default
 * Button Config, which goes out to the other games like anyone's. It picks AC-ISM, whose six buttons its moves are made for, then a
 * groove and a team, now and then a step this way or that before each choice. 1 with the pad's buttons in *out. */
int cvs2_bot_net_pad(int side, uint32_t *out)
{
    static int on = -1, t, steps, picked, wait_; static uint32_t dir, rng;
    uint32_t s = *(uint32_t *)GP(0x646640u), w = 0x5DD4C0u + 0x5B4u * (uint32_t)side; const uint8_t *b; uint16_t in;
    static const struct { uint16_t k; uint16_t pad; } MAP[10] = { { K_U, 1 }, { K_D, 2 }, { K_L, 4 }, { K_R, 8 }, { K_LP, 0x100 }, { K_MP, 0x200 }, { K_HP, 0x400 }, { K_LK, 0x10 }, { K_MK, 0x20 }, { K_HK, 0x40 } };
    if (on < 0) { const char *e = getenv("CVS2_BOT_NET"); on = e && atoi(e); rng = GetTickCount() ^ GetCurrentProcessId() * 2654435761u; if (on) s_seed = rng; }
    *out = 0;
    if (!on || !s) return 0;
    b = GP(s);
    if (b[0] == 2 && b[1] == 1 && b[2] == 2 && b[3] == 2) {
        picked = 0; t = 0;
        if (b[4] == 4 && *(uint32_t *)(GP(w) + F_OPPONENT) && !GP(0x5DD460u)[0]) {
            in = bot_input(&s_bot[side], w);
            for (int i = 0; i < 10; i++) if (in & MAP[i].k) *out |= MAP[i].pad;
        } else { if (s_bot[side].nhist) ln_flush(); s_bot[side].nhist = 0; s_bot[side].last_type = -1; }
        return 1;
    }
    if (b[0] != 2 || b[1] != 1) { s_goal = -1; return 1; }   /* loading, or a screen that needs nothing */
    if (GP(0x6468A4u)[side] == 2) { *out = choose(side, &rng); t = 0; picked = 3; return 1; }     /* the characters */
    if (wait_ > 0) { wait_--; return 1; }
    if (!t) {                                                /* what comes before the next A */
        rng = rng * 1664525u + 1013904223u;
        steps = !picked ? 1 : (int)(rng >> 24) % 6; dir = !picked ? 2u : 1u << (rng >> 20 & 3); t = 1; wait_ = picked ? 10 : 60;
        return 1;
    }
    if (t++ % 8 < 3) *out = steps > 0 ? dir : 0x10u;
    else if (t % 8 == 5) { if (steps-- <= 0) { t = 0; picked++; wait_ = 14; } else if (picked) { rng = rng * 1664525u + 1013904223u; dir = 1u << (rng >> 20 & 3); } }
    return 1;
}

static int key(unsigned vk, long lparam, int down)
{
    if (vk == VK_F10 && down) {
        if (!(lparam & (1L << 30))) { InterlockedXor(&s_on, 1); note(); }
        return 1;
    }
    return vk == VK_F10;                                   /* not Windows' menu key */
}
int  cvs2_bot_on(void) { return s_on != 0; }
int  cvs2_bot_level(void) { return s_level; }
void cvs2_bot_set(int on) { InterlockedExchange(&s_on, on != 0); note(); }
void cvs2_bot_level_set(int v) { s_level = v < 1 ? 1 : v > 10 ? 10 : v; note(); }
void cvs2_bot_init(void)
{
    const char *e;
    { extern int cvs2_ini_int(const char *, const char *, int); cvs2_bot_level_set(cvs2_ini_int("bot", "level", s_level)); }
    if ((e = getenv("CVS2_BOT_LEVEL")) != NULL) { s_level = atoi(e); if (s_level < 1) s_level = 1; if (s_level > 10) s_level = 10; }
    if ((e = getenv("CVS2_BOT_SIDE")) != NULL) s_want = !strcmp(e, "both") ? 2 : e[0] == '1' ? 0 : e[0] == '2' ? 1 : -1;
    if ((e = getenv("CVS2_BOT_SEED")) != NULL) s_seed = (uint32_t)atoi(e);
    if ((e = getenv("CVS2_BOT_LOG")) != NULL && *e) s_log = fopen(e, getenv("CVS2_BOT_NET") ? "a" : "w");      /* a room starts a game for each match */
    if ((e = getenv("CVS2_BOT")) != NULL && atoi(e)) s_on = 1;
    if ((e = getenv("CVS2_BOT_CPU")) != NULL) s_cpu = atoi(e);
    if ((e = getenv("CVS2_BOT_HZ")) != NULL) s_hz = (unsigned)atoi(e);
    if ((e = getenv("CVS2_LAB")) != NULL) snprintf(s_lab_dir, sizeof s_lab_dir, "%s", e);
    xbox_fb_key_hook = key;
    ln_load();
    if (s_on) note();
}
