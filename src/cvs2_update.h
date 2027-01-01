/* cvs2_update.h - the game's own update for Xbox Live.
 *
 * Capcom's update (certificate version 0x102) is a newer default.xbe; Insignia lets no other USA version sign in, and this port is
 * made from it. Players have the disc: its default.xbe is brought to the updated one in memory, each time it is read, with the
 * difference scripts/make_update.py wrote. Nothing on the player's drive changes. */
#ifndef CVS2_UPDATE_H
#define CVS2_UPDATE_H
#include <stdlib.h>
#include <string.h>
#include "sha256.h"
#include "cvs2_update.inc"

static int cvs2_update_is(const void *p, size_t n, const unsigned char want[32])
{
    Sha s = SHA_START; char got[72], hex[72]; int i;
    sha_add(&s, (const uint8_t *)p, n); sha_hex(&s, got);
    for (i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", want[i]);
    return !strcmp(got, hex);
}

static uint32_t cvs2_update_num(const unsigned char **p, const unsigned char *end)
{
    uint32_t v = 0; int s = 0;
    while (*p < end && s < 35) { unsigned char c = *(*p)++; v |= (uint32_t)(c & 127) << s; s += 7; if (c < 128) break; }
    return v;
}

/* 1: *data (from malloc) is the updated program now, or was already; 0: neither that nor the USA disc's, and left alone. */
static int cvs2_update(void **data, size_t *size)
{
    const unsigned char *a = (const unsigned char *)*data, *d = UPDATE_DATA, *end = d + sizeof UPDATE_DATA;
    unsigned char *o;
    size_t n = 0, at = 0;
    if (cvs2_update_is(a, *size, UPDATE_TO)) return 1;
    if (!cvs2_update_is(a, *size, UPDATE_FROM) || !(o = (unsigned char *)malloc(CVS2_UPDATE_SIZE))) return 0;
    while (n < CVS2_UPDATE_SIZE && d < end) {
        uint32_t m = cvs2_update_num(&d, end); size_t e = n + cvs2_update_num(&d, end);
        at = m & 1 ? at - (m / 2 + 1) : at + m / 2;
        if (e > CVS2_UPDATE_SIZE) break;
        while (n < e) {
            size_t c = cvs2_update_num(&d, end), l = cvs2_update_num(&d, end);
            if (c + l > e - n || !(c + l) || at > *size || c > *size - at || l > (size_t)(end - d)) goto bad;
            memcpy(o + n, a + at, c); memcpy(o + n + c, d, l); d += l; n += c + l; at += c + l;
        }
    }
    if (n != CVS2_UPDATE_SIZE || !cvs2_update_is(o, n, UPDATE_TO)) goto bad;
    free(*data); *data = o; *size = n;
    return 1;
bad:
    free(o);
    return 0;
}
#endif
