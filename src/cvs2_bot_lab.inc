/* cvs2_bot_lab.inc - the move lab (part of cvs2_bot.c): CVS2_LAB=<folder>, in Training. For player 1's character it reads
 * <folder>/in_<type>.txt (lines "kind|name|seq", scripts/movelab.py), plays every input frame by frame against player 2
 * from several distances, against no guard, a standing guard and a crouching guard, then tries each normal cancelled into
 * each special and super, and writes what happened to <folder>/out_<type>.txt, "DONE" last. */
#define LAB_MAX 120
typedef struct { int kind, ok; char name[24], seq[96]; Move m; } LabMove;
typedef struct {
    int started, contact, blocked, dmg, end, dfree, maxy, x0, x1, cost, r2, special, level, status, kick, threw, again, maxhits, moved;
} LabRun;
static char s_lab_dir[260];
static LabMove s_lm[LAB_MAX];
static int s_ln, s_li, s_lstep, s_ltype = -1, s_ldone, s_lphase, s_lt, s_lcalm, s_ldist, s_lguard, s_ltries, s_lc_a, s_lc_b, s_lcan_t, s_lcan_n, s_lhold;
static LabRun s_run;
static Seg s_lseg[MAXSEG], s_lseg2[MAXSEG];
static int s_lnseg, s_llast = -1, s_lnocan, s_lintro;
static FILE *s_lout;
static const int lab_far[] = { 300, 250, 200, 160, 120, 90, 65 }, lab_air[] = { 200, 180, 160, 140, 120, 100, 80 };


static void lab_speed(int fast) { cvs2_no_draw = fast; const char *e = getenv("CVS2_LAB_HZ"); xbox_set_vblank_hz(fast && e ? (unsigned)atoi(e) : 60); }

static int lab_next_combo(void);
static void lab_open(int type)
{
    char p[300], line[200]; FILE *f;
    snprintf(p, sizeof p, "%s/in_%02d.txt", s_lab_dir, type);
    s_ltype = type; s_ln = s_li = s_lstep = s_lphase = 0; s_ldone = 1; s_lc_a = s_lc_b = -1;
    if (!(f = fopen(p, "r"))) return;
    while (s_ln < LAB_MAX && fgets(line, sizeof line, f)) {
        LabMove *l = &s_lm[s_ln]; char *a = strchr(line, '|'), *b = a ? strchr(a + 1, '|') : NULL;
        if (!b) continue;
        *a = *b = 0; b[1 + strcspn(b + 1, "\r\n")] = 0;
        memset(l, 0, sizeof *l);
        l->kind = atoi(line); snprintf(l->name, sizeof l->name, "%s", a + 1); snprintf(l->seq, sizeof l->seq, "%s", b + 1);
        {                                       /* measured before (cancels only): "|r2|special|damage|startup|reach_min" */
            char *q = strchr(l->seq, '|'); int v[5];
            if (q && sscanf(q, "|%d|%d|%d|%d|%d", v, v + 1, v + 2, v + 3, v + 4) == 5) {
                *q = 0; l->ok = 1; l->m.r2 = (uint8_t)v[0]; l->m.special = (uint8_t)v[1]; l->m.damage = (int16_t)v[2]; l->m.startup = (int16_t)v[3]; l->m.reach_min = (int16_t)v[4];
                s_lphase = 1;
            }
        }
        s_ln++;
    }
    fclose(f);
    snprintf(p, sizeof p, "%s/out_%02d.txt", s_lab_dir, type);
    s_lout = fopen(p, "w"); s_ldone = !s_lout;
    if (!s_ldone) lab_speed(1);
    if (!s_ldone && s_lphase == 1) { if (lab_next_combo()) { s_ldist = s_lm[s_lc_a].m.reach_min; s_lguard = 0; } else { fprintf(s_lout, "DONE\n"); fclose(s_lout); s_ldone = 1; lab_speed(0); } }
}
static int lab_close_dist(const LabMove *l) { return l->kind == MK_AIR ? 120 : l->kind == MK_NORMAL && l->name[0] == '6' ? 75 : 45; }

/* What to try next after s_run; sets s_ldist/s_lguard. 0: this move is finished. */
static int lab_next(LabMove *l)
{
    Move *m = &l->m; const LabRun *r = &s_run; int hit = r->contact >= 0 && !r->blocked, k;
    if (s_lstep == 0) { s_ldist = lab_close_dist(l); s_lguard = 0; s_lstep = 1; memset(m, 0, sizeof *m); m->startup = -1; m->reach = -1; return 1; }
    if (s_lstep == 1) {
        if (r->started < 0 && l->kind != MK_MOVE) return 0;
        m->r2 = (uint8_t)r->r2; m->special = (uint8_t)r->special; m->level = (uint8_t)r->level; m->status = (uint8_t)r->status; m->kick = (uint8_t)r->kick;
        m->duration = (int16_t)r->end; m->rise = (int16_t)r->maxy; m->dx = (int16_t)(r->x1 - r->x0); m->cost = (int16_t)r->cost;
        if (l->kind == MK_MOVE) { l->ok = 1; return 0; }
        if ((l->kind == MK_SPECIAL || l->kind == MK_SUPER) && r->r2 != R2_SPECIAL && r->r2 != R2_SUPER && !(l->kind == MK_SPECIAL && r->threw && l->name[0] != '6')) return 0;
        if (l->kind == MK_AIR) {} else if (r->r2 == R2_SUPER) l->kind = MK_SUPER; else if (l->kind == MK_SUPER) l->kind = MK_SPECIAL;
        if (l->kind == MK_THROW && !r->threw) return 0;
        if (l->kind == MK_NORMAL && r->threw) return 0;
        if (l->kind == MK_SPECIAL || l->kind == MK_SUPER)
            for (k = 0; k < s_li; k++)      /* the same move by another motion */
                if (s_lm[k].ok && s_lm[k].kind == l->kind && s_lm[k].m.r2 == m->r2 && s_lm[k].m.special == m->special && s_lm[k].m.level == m->level) return 0;
        if (hit) {
            m->startup = (int16_t)r->contact; m->damage = (int16_t)(r->dmg / 100); m->reach_min = m->reach = (int16_t)s_ldist; m->far_t = m->startup;
            k = r->dfree - r->end; m->adv_hit = (int8_t)(k > 120 ? 120 : k < -120 ? -120 : k);
        }
        l->ok = 1; s_lstep = l->kind == MK_NORMAL ? 12 : 10;      /* no normal reaches past 200 */
        if (l->kind == MK_THROW) { m->stand = m->crouch = G_HIT; m->reach = 48; return 0; }
        s_ltries = 0;
        s_ldist = l->kind == MK_AIR ? lab_air[0] : lab_far[s_lstep - 10];
        return 1;
    }
    if (s_lstep >= 10 && s_lstep < 20) {        /* from far to near until it connects */
        if (hit) {
            m->reach = (int16_t)s_ldist; m->far_t = (int16_t)r->contact;
            if (m->startup < 0) { m->startup = (int16_t)r->contact; m->damage = (int16_t)(r->dmg / 100); m->reach_min = m->reach; k = r->dfree - r->end; m->adv_hit = (int8_t)(k > 120 ? 120 : k < -120 ? -120 : k); }
            s_lstep = 20;
        } else {
            s_lstep++;
            k = s_lstep - 10;
            if (k >= (int)(sizeof lab_far / sizeof lab_far[0]) || (l->kind != MK_AIR && lab_far[k] <= m->reach_min)) s_lstep = 20;
            else { s_ldist = l->kind == MK_AIR ? lab_air[k] : lab_far[k]; return 1; }
        }
        if (m->startup < 0) return 0;           /* never hits an idle opponent: keep it, unused */
        s_ldist = m->reach_min; s_lguard = 1; s_lstep = 21;
        return 1;
    }
    if (s_lstep == 21 || s_lstep == 22) {
        int g = r->contact < 0 ? G_MISS : r->blocked ? G_BLOCK : G_HIT;
        if (s_lstep == 21) m->stand = (uint8_t)g; else m->crouch = (uint8_t)g;
        if (g == G_BLOCK) { k = r->dfree - r->end; m->adv_block = (int8_t)(k > 120 ? 120 : k < -120 ? -120 : k); }
        else if (s_lstep == 21) m->adv_block = ADV_NONE;
        if (s_lstep == 22) return 0;
        s_lguard = 2; s_lstep = 22;
        return 1;
    }
    return 0;
}
static void lab_write(const LabMove *l)
{
    const Move *m = &l->m; static const char *k[] = { "MK_NORMAL", "MK_AIR", "MK_SPECIAL", "MK_SUPER", "MK_THROW", "MK_MOVE" };
    const char *c = l->seq; int charge = 0;
    if (l->name[0] == '[') { c = strchr(l->seq, '*'); charge = c ? atoi(c + 1) : 0; }
    fprintf(s_lout, "    { %d, %s, \"%s\", \"%s\", %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d },\n", s_ltype, k[l->kind], l->name, l->seq,
            m->startup, charge, m->duration, m->reach_min, m->reach, m->far_t, m->damage, m->dx, m->rise, m->stand, m->crouch, m->adv_hit, m->adv_block, m->cost,
            m->r2, m->special, m->level, m->status, m->kick);
}
/* the next cancel to try: a normal that hits on the ground close by, into a special or super */
static int lab_next_combo(void)
{
    for (;;) {
        if (++s_lc_b >= s_ln || s_lc_a < 0) { s_lc_b = 0; s_lnocan = 0; do s_lc_a++; while (s_lc_a < s_ln && !(s_lm[s_lc_a].ok && s_lm[s_lc_a].kind == MK_NORMAL && s_lm[s_lc_a].m.startup >= 0)); }
        if (s_lc_a >= s_ln) return 0;
        if (s_lm[s_lc_b].ok && s_lm[s_lc_b].name[0] != 'j' && (s_lm[s_lc_b].kind == MK_SPECIAL || s_lm[s_lc_b].kind == MK_SUPER) && s_lm[s_lc_b].m.startup >= 0 &&
            (s_lm[s_lc_b].name[0] != '[' || s_lm[s_lc_a].name[0] == '2')) return 1;     /* charged while crouching */
    }
}
static void lab_place(uint32_t w, int x) { *(int32_t *)GP(w + F_X) = x * 65536; }

/* once a frame, before player 1's input is read */
static void lab_frame(uint32_t w1, uint32_t w2, uint16_t in[2])
{
    Fighter a, d; int i, combo = s_lphase == 1; LabRun *r = &s_run;
    in[0] = in[1] = 0;
    fighter_read(w1, &a); fighter_read(w2, &d);
    if (a.r0 != 1 || a.r1 == R1_ENTRANCE) return;
    if (a.type != s_ltype && !(s_ltype == -2 && a.type == s_llast)) { s_llast = a.type; lab_open(a.type); s_lintro = 260; s_lt = -1; s_lcalm = 0; if (!s_ldone && s_lphase == 0) lab_next(&s_lm[0]); s_ltries = 0; }
    if (s_ldone) return;
    if (s_lintro > 0) { s_lintro--; return; }           /* buttons do nothing before "Fight" */
    if (s_lt < 0) {                                     /* put both in place and wait until they stand still */
        int dist = d.x - a.x;
        *(int16_t *)GP(w2 + F_HP) = (int16_t)d.hpmax; *(int16_t *)GP(w1 + F_HP) = (int16_t)a.hpmax;
        *(int16_t *)GP(w1 + F_GAUGE) = 168; *GP(w2 + F_GUARD) = *GP(w2 + F_GUARDMAX);
        if (f_free(&a) && f_free(&d) && a.r2 == R2_STAND && d.r2 == R2_STAND) {
            if (dist < s_ldist - 3 || dist > s_ldist + 3) { if (s_lcalm > 60) s_lcalm = 0; if (s_lcalm++ < 30) { lab_place(w1, -s_ldist / 2); lab_place(w2, s_ldist - s_ldist / 2); return; } }
            if (++s_lcalm < 10) return;
        } else { s_lcalm = 0; return; }
        s_lcalm = 0; s_lt = 0; memset(r, 0, sizeof *r); r->started = r->contact = r->end = r->dfree = -1; r->x0 = a.x; s_lcan_t = -1;
        s_lnseg = seq_parse(combo ? s_lm[s_lc_a].seq : s_lm[s_li].seq, s_lseg, 0, 0);
        s_lhold = 0;
        if (combo) {
            int ch = s_lm[s_lc_b].name[0] == '[';
            s_lcan_n = seq_parse(s_lm[s_lc_b].seq, s_lseg2, 1, ch);
            if (ch) {                                   /* hold down-back first, through the normal */
                for (i = s_lnseg; i > 0; i--) { s_lseg[i].to = (int16_t)(s_lseg[i - 1].to + 62); s_lseg[i].bits = s_lseg[i - 1].bits | K_L; }
                s_lseg[0].to = 62; s_lseg[0].bits = K_D | K_L; s_lnseg++; s_lhold = K_D | K_L;
            }
        }
    }
    /* what the last frame did */
    if (s_lt > 0) {
        int busy = f_attacking(&a) || a.r2 > R2_GUARD, last = s_lseg[s_lnseg - 1].to;
        if (combo && s_lcan_t >= 0) last = s_lcan_t + s_lseg2[s_lcan_n - 1].to;
        if (a.r1 == R1_THROWING) r->threw = 1;
        if (busy && a.r1 == R1_FREE && (r->started < 0 || (a.r2 != r->r2 && (a.r2 == R2_SPECIAL || a.r2 == R2_SUPER)))) {
            r->started = s_lt; r->r2 = a.r2; r->special = a.special; r->level = a.level; r->status = a.status; r->kick = a.kick;
        }
        if (r->threw && r->started < 0) { r->started = s_lt; r->r2 = R2_NORMAL; }
        if (168 - a.gauge > r->cost) r->cost = 168 - a.gauge;
        if (a.y > r->maxy) r->maxy = a.y;
        if (d.r1 == R1_HIT || d.r1 == R1_THROWN) {
            if (r->contact < 0) { r->contact = s_lt; r->blocked = f_blocked(&d); if (combo) s_lcan_t = s_lt; }
            r->dfree = -1;
        } else if (r->contact >= 0 && r->dfree < 0) { r->dfree = s_lt; }
        if (r->dfree >= 0 && r->maxhits == 0) r->maxhits = r->dmg;        /* damage before it was first free again */
        if (d.hpmax - d.hp > r->dmg) r->dmg = d.hpmax - d.hp;
        if (f_free(&a) && !d.jump) { if (r->end < 0 && s_lt >= last) { r->end = s_lt; r->x1 = a.x; } } else r->end = -1;
        {
            int wait = r->end < 0 ? 400 : r->contact < 0 && !combo && (r->r2 == R2_SPECIAL || r->r2 == R2_SUPER) && s_ldist >= 120 ? r->end + 45 : r->end + 4;
            if (s_lt >= wait && (r->contact < 0 || r->dfree >= 0 || s_lt > 500)) {
                if (r->end < 0) r->end = 400;
                if (combo) {
                    int total = r->maxhits ? r->maxhits : r->dmg;
                    const LabMove *x = &s_lm[s_lc_a], *y = &s_lm[s_lc_b];
                    if (getenv("CVS2_LAB_TRACE")) fprintf(s_lout, "#t %s > %s: contact %d r2 %d sp %d want %d/%d dmg %d first %d end %d\n", x->name, y->name, r->contact, r->r2, r->special, y->m.r2, y->m.special, r->dmg, r->maxhits, r->end);
                    if (r->contact >= 0 && r->r2 == R2_NORMAL && r->special != y->m.special) { if (++s_lnocan >= 4) s_lc_b = s_ln; }   /* this normal does not cancel */
                    else s_lnocan = 0;
                    if (r->r2 == y->m.r2 && r->special == y->m.special && total > x->m.damage * 100 + 100 && total >= r->dmg)
                        fprintf(s_lout, "#    { %d, \"%s\", \"%s\", %d },\n", s_ltype, x->name, y->name, total / 100);
                    fflush(s_lout);
                    if (!lab_next_combo()) goto done;
                    s_ldist = s_lm[s_lc_a].m.reach_min; s_lguard = 0;
                } else {
                    while (!lab_next(&s_lm[s_li])) {
                        if (s_lm[s_li].ok) lab_write(&s_lm[s_li]);
                        fflush(s_lout);
                        s_lstep = 0;
                        if (++s_li >= s_ln) {
                            s_lphase = 1;
                            if (!lab_next_combo()) goto done;
                            s_ldist = s_lm[s_lc_a].m.reach_min; s_lguard = 0;
                            break;
                        }
                    }
                }
                s_lt = -1; s_lcalm = 0;
                return;
            }
        }
    }
    for (i = 0; i < s_lnseg; i++) if (s_lt < s_lseg[i].to) { in[0] = s_lseg[i].bits; break; }
    if (i == s_lnseg) in[0] = (uint16_t)s_lhold;
    if (combo && s_lcan_t >= 0) {
        in[0] = 0;
        for (i = 0; i < s_lcan_n; i++) if (s_lt - s_lcan_t < s_lseg2[i].to) { in[0] = s_lseg2[i].bits; break; }
    }
    if (s_lguard) in[1] = (uint16_t)((d.x > a.x ? K_R : K_L) | (s_lguard == 2 ? K_D : 0));
    s_lt++;
    return;
done:
    fprintf(s_lout, "DONE\n"); fclose(s_lout); s_lout = NULL; s_ldone = 1; lab_speed(0); s_ltype = -2;
}
