/* cvs2_bot_learn.inc - what a server's bot learns from its fights (included by cvs2_bot.c). MvC2's learning, for this game.
 *
 * Each choice (which move, from how far, in which situation; to guard or not; to attack or not) is followed for LN_FRAMES: the health
 * it took off the other fighter less the health it cost. The averages shift the choices made later, more the more often one was tried.
 *
 * It is a text file, the brain (CVS2_BOT_BRAIN=<file>), read when the game starts; in a room every match is a newly started game, so a
 * changed brain counts from the next match on. One record a line, "<key> <times> <sum>", health in hundredths of a full bar's 144:
 *   m:<character>:<situation>:<distance>:<move>   situation 0 attack, 1 combo, 2 punish and anti-air
 *   n:<character>:<distance>:<attack|other>
 *   g:<character>:<distance>:<0 no guard|1 guard>
 * and "!<name>=<value>" sets how it plays (LN_SET). Characters in hex. Lines it does not know are left alone.
 *
 * After each round what it taught goes to CVS2_BOT_LEARNED=<file> in the same form: the room's window sends it to the server, which
 * adds it to the brain all its bots share (lobby/lobby_bots.c). Without CVS2_BOT_BRAIN nothing here does anything. */
#define LN_FRAMES 75
#define LN_MOVES  96
#define LN_DIST   5
#define LN_CHARS  48
enum { LC_ATTACK, LC_COMBO, LC_PUNISH, LC_N };
typedef struct { float n, s; } LnCell;
typedef struct { LnCell m[LN_CHARS][LC_N][LN_DIST][LN_MOVES], act[LN_CHARS][LN_DIST][2], g[LN_CHARS][LN_DIST][2]; } LnTab;
static LnTab s_brain, s_lnew;                              /* the brain with what this game added; only what it added */
static int s_ln_on, s_ln_added, s_ln_hp[2];             /* its health and the other's, in 144ths */
enum { SET_REACT, SET_GUARD, SET_ATTACK, SET_PUNISH, SET_ANTIAIR, SET_JUMP, SET_LEARN, SET_N };
static struct { const char *name; int v; } s_set[SET_N] = {   /* percent added to the level's own chance, but: */
    { "react", 0 },                                     /* frames it reacts later (or, below 0, sooner) */
    { "guard", 0 }, { "attack", 0 }, { "punish", 0 }, { "antiair", 0 }, { "jump", 0 },
    { "learn", 100 } };                                 /* how much the learning counts, in percent */
typedef struct { LnCell *a, *b; uint32_t t; int me, opp; } LnWait;
static LnWait s_lw[64]; static int s_nlw; static uint32_t s_ln_frame;

static int ln_dist(int d) { return d < 50 ? 0 : d < 90 ? 1 : d < 140 ? 2 : d < 220 ? 3 : 4; }
static void ln_settle(int all)
{
    int i, k = 0;
    for (i = 0; i < s_nlw; i++) {
        LnWait *w = &s_lw[i];
        if (all || s_ln_frame - w->t >= LN_FRAMES) {
            float r = (float)((w->opp - s_ln_hp[1]) - (w->me - s_ln_hp[0]));
            w->a->n += 1; w->a->s += r; w->b->n += 1; w->b->s += r; s_ln_added = 1;
        } else s_lw[k++] = *w;
    }
    s_nlw = k;
}
static void ln_note(LnCell *a, LnCell *b)
{
    if (!s_ln_on || s_nlw >= 64) return;
    s_lw[s_nlw].a = a; s_lw[s_nlw].b = b; s_lw[s_nlw].t = s_ln_frame; s_lw[s_nlw].me = s_ln_hp[0]; s_lw[s_nlw++].opp = s_ln_hp[1];
}
static void ln_move(int type, int ctx, int dist, int i)
{
    if (type >= 0 && type < LN_CHARS && i >= 0 && i < LN_MOVES) ln_note(&s_brain.m[type][ctx][ln_dist(dist)][i], &s_lnew.m[type][ctx][ln_dist(dist)][i]);
}
static void ln_act(int type, int dist, int a) { if (type >= 0 && type < LN_CHARS) ln_note(&s_brain.act[type][ln_dist(dist)][a], &s_lnew.act[type][ln_dist(dist)][a]); }
static void ln_guard(int type, int dist, int g) { if (type >= 0 && type < LN_CHARS) ln_note(&s_brain.g[type][ln_dist(dist)][g], &s_lnew.g[type][ln_dist(dist)][g]); }

static int ln_clamp(float v, int lim) { v *= (float)s_set[SET_LEARN].v / 100.0f; return v > (float)lim ? lim : v < (float)-lim ? -lim : (int)v; }
/* Points for a move from here (pick() counts 25 for 1 of health): how much better than this character's other moves here it did, held
 * back while it was tried only a few times. */
static int ln_points(int type, int ctx, int dist, int i)
{
    const LnCell *c; float n = 0, s = 0; int k;
    if (!s_ln_on || type < 0 || type >= LN_CHARS || i < 0 || i >= LN_MOVES) return 0;
    c = s_brain.m[type][ctx][ln_dist(dist)];
    if (c[i].n < 1) return 0;
    for (k = 0; k < LN_MOVES; k++) { n += c[k].n; s += c[k].s; }
    return ln_clamp(25.0f * (c[i].s / c[i].n - s / n) * c[i].n / (c[i].n + 12), 400);
}
/* Percent to add to a yes-or-no chance: how the yes went against the no. */
static int ln_two(const LnCell *yes, const LnCell *no, int lim)
{
    float k = yes->n < no->n ? yes->n : no->n;
    return !s_ln_on || k < 1 ? 0 : ln_clamp(6.0f * (yes->s / yes->n - no->s / no->n) * k / (k + 40), lim);
}
static int ln_act_adj(int type, int dist) { const LnCell *c = s_brain.act[(unsigned)type % LN_CHARS][ln_dist(dist)]; return ln_two(&c[0], &c[1], 20); }
static int ln_guard_adj(int type, int dist) { const LnCell *c = s_brain.g[(unsigned)type % LN_CHARS][ln_dist(dist)]; return ln_two(&c[1], &c[0], 25); }

static LnCell *ln_find(LnTab *t, const char *key)
{
    unsigned c, x, d, i; char nm[48]; int n, k;
    if (sscanf(key, "m:%x:%u:%u:%47s", &c, &x, &d, nm) == 4 && c < LN_CHARS && x < LC_N && d < LN_DIST) {
        const Move *mv = moves_of((int)c, &n);
        for (k = 0; mv && k < n && k < LN_MOVES; k++) if (!strcmp(mv[k].name, nm)) return &t->m[c][x][d][k];
        return NULL;
    }
    if (sscanf(key, "n:%x:%u:%47s", &c, &d, nm) == 3 && c < LN_CHARS && d < LN_DIST) return !strcmp(nm, "attack") ? &t->act[c][d][0] : !strcmp(nm, "other") ? &t->act[c][d][1] : NULL;
    if (sscanf(key, "g:%x:%u:%u", &c, &d, &i) == 3 && c < LN_CHARS && d < LN_DIST && i < 2) return &t->g[c][d][i];
    return NULL;
}
static void ln_write(FILE *f, const LnTab *t)
{
    int c, x, d, i, n;
    for (c = 0; c < LN_CHARS; c++) {
        const Move *mv = moves_of(c, &n);
        for (x = 0; mv && x < LC_N; x++) for (d = 0; d < LN_DIST; d++) for (i = 0; i < n && i < LN_MOVES; i++)
            if (t->m[c][x][d][i].n > 0) fprintf(f, "m:%02X:%d:%d:%s %.6g %.6g\n", c, x, d, mv[i].name, t->m[c][x][d][i].n, t->m[c][x][d][i].s);
        for (d = 0; d < LN_DIST; d++) for (i = 0; i < 2; i++) {
            if (t->act[c][d][i].n > 0) fprintf(f, "n:%02X:%d:%s %.6g %.6g\n", c, d, i ? "other" : "attack", t->act[c][d][i].n, t->act[c][d][i].s);
            if (t->g[c][d][i].n > 0) fprintf(f, "g:%02X:%d:%d %.6g %.6g\n", c, d, i, t->g[c][d][i].n, t->g[c][d][i].s);
        }
    }
}
static void ln_load(void)
{
    const char *p = getenv("CVS2_BOT_BRAIN"); char line[200], key[100]; float n, s; int i, recs = 0; FILE *f;
    if (!p || !*p) return;
    s_ln_on = 1;                                        /* no file yet: it starts from nothing */
    if ((f = fopen(p, "r")) == NULL) return;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '!') {
            char *eq = strchr(line, '=');
            if (!eq) continue;
            *eq = 0;
            for (i = 0; i < SET_N; i++) if (!strcmp(line + 1, s_set[i].name)) { int v = atoi(eq + 1); s_set[i].v = v < -60 ? -60 : v > 300 ? 300 : v; }
        } else if (sscanf(line, "%99s %f %f", key, &n, &s) == 3 && n > 0 && n < 1e7f && s > -3e9f && s < 3e9f) {
            LnCell *c = ln_find(&s_brain, key);
            if (c) { c->n = n; c->s = s; recs++; }
        }
    }
    fclose(f);
    fprintf(stderr, "[BOT] brain: %d records\n", recs);
}
/* A round is over: what it taught goes out. */
static void ln_flush(void)
{
    const char *p = getenv("CVS2_BOT_LEARNED"); FILE *f;
    if (!s_ln_on) return;
    ln_settle(1);
    if (!s_ln_added) return;
    s_ln_added = 0;
    if (p && *p && (f = fopen(p, "a")) != NULL) { ln_write(f, &s_lnew); fclose(f); fprintf(stderr, "[BOT] what the round taught is written\n"); }
    memset(&s_lnew, 0, sizeof s_lnew);
}
