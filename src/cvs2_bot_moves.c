/* cvs2_bot_moves.c - the measured move library and the reader of its button strings. */
#include <stdlib.h>
#include <string.h>
#include "cvs2_fighters.h"
#include "cvs2_bot_moves.h"
static const Move lib[] = {
#include "cvs2_bot_moves.inc"
    { 0xFF, 0, "", "" }
};
static const Combo combos[] = {
#include "cvs2_bot_combos.inc"
    { 0xFF, "", "", 0 }
};
const Move *moves_of(int type, int *n)
{
    int i = 0, a;
    while (lib[i].type != 0xFF && lib[i].type != type) i++;
    for (a = i; lib[i].type == type; i++) {}
    *n = i - a;
    return *n ? &lib[a] : NULL;
}
const Combo *combos_of(int type, int *n)
{
    int i = 0, a;
    while (combos[i].type != 0xFF && combos[i].type != type) i++;
    for (a = i; combos[i].type == type; i++) {}
    *n = i - a;
    return *n ? &combos[a] : NULL;
}
const Move *move_named(int type, const char *name)
{
    int n, i; const Move *m = moves_of(type, &n);
    for (i = 0; i < n; i++) if (!strcmp(m[i].name, name)) return &m[i];
    return NULL;
}
int seq_parse(const char *s, Seg *out, int quick, int skip_first)
{
    static const uint16_t dir[10] = { 0, K_D | K_L, K_D, K_D | K_R, K_L, 0, K_R, K_U | K_L, K_U, K_U | K_R };
    int n = 0, t = 0;
    while (*s && n < MAXSEG) {
        uint16_t b = 0; int f = 1;
        for (; *s && *s != ','; s++) {
            if (*s >= '1' && *s <= '9') b |= dir[*s - '0'];
            else if (*s == '*') { f = (int)strtol(s + 1, (char **)&s, 10); s--; }
            else switch (*s) { case 'a': b |= K_LP; break; case 'b': b |= K_MP; break; case 'c': b |= K_HP; break;
                               case 'x': b |= K_LK; break; case 'y': b |= K_MK; break; case 'z': b |= K_HK; break; }
        }
        if (*s == ',') s++;
        if (skip_first) { skip_first = 0; continue; }
        if (quick && f < 20 && !(b & 0x770)) f = 1;
        t += f; out[n].to = (int16_t)t; out[n++].bits = b;
    }
    return n;
}
