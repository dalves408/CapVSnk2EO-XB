/* texture_remove.h - takes the installed hi-res pack away again (the F1 menu, VIDEO). Only what the pack brought goes: the files its
 * manifest.txt lists ("<sha256> <bytes> <path>"), the list and the README, then the folders that are empty after it. A player's own
 * pictures in texture_pack stay. Included by texture_job.c (Windows) and port/src/texture_job_posix.c, which give TR_FOLDER_GONE(path). */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 1: texture_pack in dir holds an installed pack */
static int tr_pack_in(const char *dir)
{
    char p[1400]; FILE *f;
    snprintf(p, sizeof p, "%s/texture_pack/manifest.txt", dir);
    if (!(f = fopen(p, "rb"))) return 0;
    fclose(f); return 1;
}

/* A path of the list, relative, going nowhere else */
static int tr_safe(const char *s)
{
    if (!*s || *s == '/' || strchr(s, '\\') || strchr(s, ':')) return 0;
    for (; s; s = strchr(s, '/')) { if (*s == '/') s++; if (*s == '.' || *s == '/' || !*s) return 0; }
    return 1;
}

/* How many files went; *left: how many of the pack's could not be deleted (the list stays then, to try again) */
static int tr_remove(const char *dir, int *left)
{
    char p[1400], *b = NULL, *l, *e; FILE *f; long n = -1; int pass, gone = 0, bad = 0;
    *left = 0;
    snprintf(p, sizeof p, "%s/texture_pack/manifest.txt", dir);
    if (!(f = fopen(p, "rb"))) return 0;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 0 || n > (4 << 20) || !(b = malloc((size_t)n + 1)) || fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); *left = 1; return 0; }
    b[n] = 0; fclose(f);
    for (pass = 0; pass < 2; pass++)                 /* the files, then their folders, from the deepest */
        for (l = b; *l; l = e + 1) {
            char path[600], *s; size_t k;
            if (!(e = strchr(l, '\n'))) break;
            k = (size_t)(e - l);
            if (k < 68 || l[64] != ' ' || !(s = memchr(l + 65, ' ', k - 65))) continue;
            s++; k = (size_t)(e - s);
            if (k && s[k - 1] == '\r') k--;
            if (!k || k >= sizeof path) continue;
            memcpy(path, s, k); path[k] = 0;
            if (!tr_safe(path)) continue;
            if (!pass) {
                FILE *t;
                snprintf(p, sizeof p, "%s/texture_pack/%s", dir, path);
                if (!remove(p)) gone++;
                else if ((t = fopen(p, "rb")) != NULL) { fclose(t); bad++; }
            } else while ((s = strrchr(path, '/')) != NULL) { *s = 0; snprintf(p, sizeof p, "%s/texture_pack/%s", dir, path); TR_FOLDER_GONE(p); }
        }
    free(b);
    if (!bad) {
        snprintf(p, sizeof p, "%s/texture_pack/README.txt", dir); remove(p);
        snprintf(p, sizeof p, "%s/texture_pack/manifest.txt", dir); remove(p);
        snprintf(p, sizeof p, "%s/texture_pack", dir); TR_FOLDER_GONE(p);
    }
    *left = bad;
    return gone;
}

/* A download that was never finished: dir/Downloads/<sum>. look: only say whether there is one. */
static int tr_download(const char *dir, const char *sum, int look)
{
    static const char *const N[] = { "texture.bin", "texture.bin.part", "texture.bin.etag" };
    char p[1400]; int i, n = 0; FILE *f;
    for (i = 0; i < 3; i++) {
        snprintf(p, sizeof p, "%s/Downloads/%s/%s", dir, sum, N[i]);
        if (look) { if ((f = fopen(p, "rb")) != NULL) { fclose(f); n++; } } else if (!remove(p)) n++;
    }
    if (!look) { snprintf(p, sizeof p, "%s/Downloads/%s", dir, sum); TR_FOLDER_GONE(p); }
    return n;
}
