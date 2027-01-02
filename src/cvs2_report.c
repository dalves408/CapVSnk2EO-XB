/* cvs2_report.c - "Report a problem" in the menu, on Windows and Linux (Android's is Report.java): the last logs, the settings
 * and what the game was doing, in data\reports\cvs2-report-<date>.zip, without names, addresses, room keys and ids. Its folder
 * opens, and the project's page for a new issue, where the player writes what happened and drags the file in. Nothing is sent
 * by itself. The cleaning is ReportText.java's, line for line: change both (scripts/report_test.py compares them). */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cvs2_diag.h"
#ifdef _WIN32
#include <shellapi.h>
#endif

#define NEW_ISSUE "https://github.com/dalves408/CapVSnk2EO-XB/issues/new"
#define LOGS 10
#define MOST (24u << 20)                 /* of text, which packs to about a tenth */
#define LINE 16384

#include "../lobby/lobby_version.h"
extern const char *cvs2_data_dir(void);
static const char *cvs2_game_version(void) { return LOBBY_VERSION; }
extern void cvs2_overlay_video_line(char *out, size_t n);

/* ---- a line without what is nobody's business ----------------------------------------------------------------------- */
#ifndef SEEN
#define SEEN 4096
#endif
typedef struct { char *s[SEEN]; int kind[SEEN], no[SEEN], n; char name[128]; } Seen;
static const char *const KIND[] = { "player", "room", "address", "id", "mail" };
enum { K_PLAYER, K_ROOM, K_ADDR, K_ID, K_MAIL };

static int word(int c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static int alnum(int c) { return word(c) && c != '_'; }
static int digit(int c) { return c >= '0' && c <= '9'; }
static int hexd(int c) { return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
static int space(int c) { return c == ' ' || (c >= 9 && c <= 13); }

/* The same text gets the same number all through a report, so it still tells who did what. Returns where the line goes on. */
static char *hide(Seen *k, char *line, char *a, char *b, int kind)
{
    char as[40];
    size_t n = (size_t)(b - a), m;
    int i, no = 1;
    if (a == b || *a == '<') return b;
    for (i = 0; i < k->n; i++) if (k->kind[i] == kind) { if (strlen(k->s[i]) == n && !memcmp(k->s[i], a, n)) break; no++; }
    if (i < k->n) no = k->no[i];
    else if (k->n < SEEN && (k->s[i] = malloc(n + 1)) != NULL) { memcpy(k->s[i], a, n); k->s[i][n] = 0; k->kind[i] = kind; k->no[i] = no; k->n++; }
    m = (size_t)snprintf(as, sizeof as, "<%s-%d>", KIND[kind], no);
    if (strlen(line) - n + m >= LINE) { *a = 0; return a; }
    memmove(a + m, b, strlen(b) + 1);
    memcpy(a, as, m);
    return a + m;
}

static void clean(Seen *k, char *l)
{
    static const char *const AT[] = { "--lobby-addr ", "--lobby ", "room at ", "connected to ", "cannot resolve ", "leaving the room at " };
    char *p, *q, *e;
    int i, n;
    if (l[0] == '[' || strstr(l, "room") || strstr(l, "lobby")) {
        if ((p = strstr(l, "joining the room at ")) != NULL) {
            for (q = p + 20; *q && !space(*q); q++) { }
            if (q > p + 20 && !strncmp(q, " as ", 4)) hide(k, l, q + 4, q + strlen(q), K_PLAYER);
        }
        for (p = l; (p = strstr(p, "in the room \"")) != NULL; ) {          /* in the room "NAME" as PLAYER (12) */
            char *r = p + 13, *as = strstr(r, "\" as "), *end = NULL;
            if (!as) break;
            for (q = as + 5; (q = strstr(q, " (")) != NULL; q++) { e = q + 2; if (*e == '-') e++; if (digit(*e)) { while (digit(*e)) e++; if (*e == ')') end = q; } }
            if (!end) break;
            hide(k, l, as + 5, end, K_PLAYER);
            p = hide(k, l, r, as, K_ROOM);
        }
        if ((p = strstr(l, ", winner ")) != NULL && p[9] && p[9] != '?') hide(k, l, p + 9, p + strlen(p), K_PLAYER);
        if ((p = strstr(l, "told the server: ")) != NULL && p[17]) strcpy(p + 17, "<text>");
        for (i = 0; i < 6; i++) for (p = l; (p = strstr(p, AT[i])) != NULL; ) {
            p += strlen(AT[i]);
            if (i < 2) { while (*p == ' ') p++; if (*p == '"') p++; }
            for (q = p; *q && *q != '"' && *q != ';' && !space(*q); q++) { }
            p = hide(k, l, p, q, K_ADDR);
        }
    }
    for (p = l; *p; ) {                                                     /* 32 or more hex digits in a row */
        if (!hexd(*p) || (p > l && alnum(p[-1]))) { p++; continue; }
        for (q = p; hexd(*q); q++) { }
        p = q - p >= 32 && !alnum(*q) ? hide(k, l, p, q, K_ID) : q;
    }
    for (p = l; (p = strchr(p, '@')) != NULL; ) {                           /* mail addresses */
        for (q = p; q > l && (word(q[-1]) || strchr(".+-", q[-1])); q--) { }
        for (e = p + 1; word(*e) || *e == '-'; e++) { }
        for (n = 0; e > p + 1 && *e == '.' && (word(e[1]) || e[1] == '-'); n++) for (e++; word(*e) || *e == '-'; e++) { }
        if (q < p && n) p = hide(k, l, q, e, K_MAIL); else p++;
    }
    for (p = l; *p; ) {                                                     /* 1.2.3.4 */
        if (!digit(*p) || (p > l && (word(p[-1]) || p[-1] == '.'))) { p++; continue; }
        for (q = p, n = 0; ; q++) { for (i = 0; digit(*q); q++) i++; if (i < 1 || i > 3) { n = 0; break; } if (++n == 4 || *q != '.') break; }
        for (e = q, i = 0; word(*e) || *e == '.'; e++) if (word(*e)) i = 1;
        p = n == 4 && !i ? hide(k, l, p, q, K_ADDR) : p + 1;
    }
    for (p = l; *p; ) {                                                     /* fe80::1 */
        int colons = 0, most = 0, run = 0, any = 0, two = 0;
        if ((!hexd(*p) && *p != ':') || (p > l && (word(p[-1]) || p[-1] == ':'))) { p++; continue; }
        for (q = p; hexd(*q) || *q == ':'; q++) if (*q == ':') { colons++; run = 0; } else { any = 1; if (++run > most) most = run; }
        for (i = 0; i < 4 && hexd(p[i]); i++) { }
        if (i == 4 && p[4] == ':' && (!strncmp(p, "fe80", 4) || (p[0] == 'f' && (p[1] == 'c' || p[1] == 'd')) || p[0] == '2')) for (e = p + 5; e + 1 < q; e++) if (*e == ':') two = 1;
        p = two || (any && colons >= 4 && colons <= 7 && most <= 4 && !word(*q)) ? hide(k, l, p, q, K_ADDR) : q;
    }
    if (k->name[0]) for (p = l; (p = strstr(p, k->name)) != NULL; ) p = hide(k, l, p, p + strlen(k->name), K_PLAYER);
}

static int has(const char *s, size_t n, const char *w)
{
    size_t m = strlen(w), i;
    for (i = 0; i + m <= n; i++) if (!_strnicmp(s + i, w, m)) return 1;
    return 0;
}
static void setting(Seen *k, char *l)                                       /* one line of settings.ini */
{
    static const char *const WHOLE[] = { "name", "server", "public_name", "address", "id" };
    static const char *const PART[] = { "key", "token", "password", "addr" };
    char *p = l, *q, *v;
    int i, no = 0;
    while (space(*p)) p++;
    for (q = p; word(*q); q++) { }
    for (v = q; space(*v); v++) { }
    if (q > p && *v == '=' && v[1]) {
        for (i = 0; i < 5; i++) no |= strlen(WHOLE[i]) == (size_t)(q - p) && !_strnicmp(p, WHOLE[i], (size_t)(q - p));
        for (i = 0; i < 4; i++) no |= has(p, (size_t)(q - p), PART[i]);
        if (no) strcpy(v + 1, "<left out>");
    }
    clean(k, l);
}

/* ---- a zip file ------------------------------------------------------------------------------------------------------ */
typedef struct { uint8_t *p; size_t n, cap; int bad; uint32_t bits; int nbits; } Buf;
static void add(Buf *b, const void *p, size_t n)
{
    if (b->bad) return;
    if (b->n + n > b->cap) {
        size_t c = (b->n + n) * 2 + 65536;
        uint8_t *q = realloc(b->p, c);
        if (!q) { b->bad = 1; return; }
        b->p = q; b->cap = c;
    }
    memcpy(b->p + b->n, p, n); b->n += n;
}
static void le(Buf *b, uint32_t v, int bytes) { uint8_t x[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) }; add(b, x, (size_t)bytes); }
static void bits(Buf *b, uint32_t v, int n)
{
    b->bits |= v << b->nbits; b->nbits += n;
    while (b->nbits >= 8) { uint8_t c = (uint8_t)b->bits; add(b, &c, 1); b->bits >>= 8; b->nbits -= 8; }
}
static void code(Buf *b, uint32_t v, int n) { uint32_t r = 0; int i; for (i = 0; i < n; i++) r |= ((v >> i) & 1) << (n - 1 - i); bits(b, r, n); }
static void sym(Buf *b, int s)
{
    if (s < 144) code(b, 0x30 + s, 8); else if (s < 256) code(b, 0x190 + s - 144, 9); else if (s < 280) code(b, s - 256, 7); else code(b, 0xC0 + s - 280, 8);
}
/* Deflate with the fixed codes: text with many repeats, as logs are, still packs to about a tenth. */
static void pack(Buf *b, const uint8_t *s, size_t n)
{
    static const uint16_t LB[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const uint8_t LE[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const uint16_t DB[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    int32_t *head = malloc(65536 * sizeof *head), *prev = malloc(32768 * sizeof *prev);
    size_t i = 0, k;
    if (!head || !prev) { free(head); free(prev); b->bad = 1; return; }
    memset(head, 0xFF, 65536 * sizeof *head);
    bits(b, 1, 1); bits(b, 1, 2);
    while (i < n) {
        size_t best = 0, dist = 0, step;
        if (i + 4 <= n) {
            uint32_t h; int32_t at; int tries = 48;
            memcpy(&h, s + i, 4); h = (h * 2654435761u) >> 16;
            for (at = head[h]; at >= 0 && i - (size_t)at <= 32768 && tries--; at = prev[at & 32767]) {
                size_t m = 0, top = n - i < 258 ? n - i : 258;
                while (m < top && s[at + m] == s[i + m]) m++;
                if (m > best) { best = m; dist = i - (size_t)at; if (m == top) break; }
                if (prev[at & 32767] >= at) break;
            }
        }
        if (best >= 4) {
            int c = 28, d = 29;
            while (LB[c] > best) c--;
            while (DB[d] > dist) d--;
            sym(b, 257 + c); bits(b, (uint32_t)(best - LB[c]), LE[c]);
            code(b, (uint32_t)d, 5); bits(b, (uint32_t)(dist - DB[d]), d < 4 ? 0 : d / 2 - 1);
            step = best;
        } else { sym(b, s[i]); step = 1; }
        for (k = 0; k < step; k++, i++) if (i + 4 <= n) { uint32_t h; memcpy(&h, s + i, 4); h = (h * 2654435761u) >> 16; prev[i & 32767] = head[h]; head[h] = (int32_t)i; }
    }
    sym(b, 256);
    if (b->nbits) bits(b, 0, 8 - b->nbits);
    free(head); free(prev);
}
static uint32_t crc32(const uint8_t *p, size_t n)
{
    uint32_t t[256], c, i, j;
    for (i = 0; i < 256; i++) { for (c = i, j = 0; j < 8; j++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; }
    for (c = ~0u; n--; p++) c = t[(c ^ *p) & 255] ^ (c >> 8);
    return ~c;
}
static void entry(Buf *z, Buf *dir, int *count, const char *name, const Buf *text, const SYSTEMTIME *t)
{
    Buf d; uint32_t crc = crc32(text->p, text->n), at = (uint32_t)z->n, when;
    int i;
    memset(&d, 0, sizeof d);
    pack(&d, text->p, text->n);
    when = (uint32_t)(t->wYear - 1980) << 25 | (uint32_t)t->wMonth << 21 | (uint32_t)t->wDay << 16 | (uint32_t)t->wHour << 11 | (uint32_t)t->wMinute << 5 | (uint32_t)t->wSecond / 2;
    for (i = 0; i < 2; i++) {
        Buf *o = i ? dir : z;
        if (i) { le(o, 0x02014B50, 4); le(o, 20, 2); } else le(o, 0x04034B50, 4);
        le(o, 20, 2); le(o, 0x0800, 2); le(o, 8, 2); le(o, when, 4); le(o, crc, 4); le(o, (uint32_t)d.n, 4); le(o, (uint32_t)text->n, 4);
        le(o, (uint32_t)strlen(name), 2); le(o, 0, 2);
        if (i) { le(o, 0, 2); le(o, 0, 2); le(o, 0, 2); le(o, 0, 4); le(o, at, 4); }
        add(o, name, strlen(name));
    }
    add(z, d.p, d.n);
    if (d.bad) z->bad = 1;
    free(d.p);
    ++*count;
}

/* ---- the report ------------------------------------------------------------------------------------------------------ */
static volatile LONG s_state;            /* 0 not asked for, 1 being made, 2 there, 3 failed */
static char s_zip[MAX_PATH], s_why[120];
static char s_build[400];                /* the newest log's [BUILD] line */

static size_t tail(FILE *f, char *to, size_t most, int *cut)
{
    long size;
    fseek(f, 0, SEEK_END); size = ftell(f);
    *cut = size > (long)most;
    fseek(f, *cut ? size - (long)most : 0, SEEK_SET);
    return fread(to, 1, most, f);
}
/* A file's text, cleaned, line by line; of a file that is too long, its end. */
static void file_text(Seen *k, const char *path, int ini, size_t most, Buf *o)
{
    static const char CUT[] = "[REPORT] the start was left out\n";
    FILE *f = fopen(path, "rb");
    char *in, *l;
    size_t i, got, n = 0;
    int cut;
    memset(o, 0, sizeof *o);
    if (!f) return;
    if ((in = malloc(most + 1)) == NULL) { fclose(f); return; }
    got = tail(f, in, most, &cut);
    fclose(f);
    i = 0;
    if (cut) { while (i < got && in[i++] != '\n') { } add(o, CUT, sizeof CUT - 1); }
    l = malloc(LINE);
    for (; l && i < got; i++) {
        if (in[i] && in[i] != '\n' && in[i] != '\r' && n < LINE / 2) l[n++] = in[i];
        if (in[i] == '\n' || i + 1 == got || n == LINE / 2) {
            l[n] = 0; n = 0;
            if (ini) setting(k, l); else clean(k, l);
            if (!strncmp(l, "[BUILD] ", 8)) snprintf(s_build, sizeof s_build, "%s", l + 8);
            add(o, l, strlen(l)); add(o, "\n", 1);
        }
    }
    free(l); free(in);
}

static int by_name(const void *a, const void *b) { return strcmp((const char *)b, (const char *)a); }      /* the names are dates: newest first */
static int find_logs(char (*names)[64], int max)
{
    char p[MAX_PATH];
    WIN32_FIND_DATAA f;
    HANDLE h;
    int n = 0;
    snprintf(p, sizeof p, "%s\\logs\\cvs2-*.log", cvs2_data_dir());
    if ((h = FindFirstFileA(p, &f)) == INVALID_HANDLE_VALUE) return 0;
    do if (n < max && strlen(f.cFileName) < 64) strcpy(names[n++], f.cFileName); while (FindNextFileA(h, &f));
    FindClose(h);
    qsort(names, (size_t)n, 64, by_name);
    return n;
}
static void old_reports(const char *dir)                                    /* only the newest stays */
{
    char p[MAX_PATH];
    WIN32_FIND_DATAA f;
    HANDLE h;
    snprintf(p, sizeof p, "%s\\cvs2-report-*.zip", dir);
    if ((h = FindFirstFileA(p, &f)) == INVALID_HANDLE_VALUE) return;
    do { snprintf(p, sizeof p, "%s\\%s", dir, f.cFileName); DeleteFileA(p); } while (FindNextFileA(h, &f));
    FindClose(h);
}

static int make(void)
{
    static char names[64][64];
    Seen *k = calloc(1, sizeof *k);
    Buf z, d, t;
    SYSTEMTIME now;
    char p[MAX_PATH], dir[MAX_PATH], as[90], video[512];
    size_t left = MOST, end;
    int i, n, count = 0, ok = 0;
    DWORD w = 0;
    HANDLE h;
    if (!k) { strcpy(s_why, "no memory"); return 0; }
    memset(&z, 0, sizeof z); memset(&d, 0, sizeof d);
    GetLocalTime(&now);
    snprintf(p, sizeof p, "%s\\settings.ini", cvs2_data_dir());
    {                                                                       /* the player's own name, wherever it stands */
        static char ini[65536]; FILE *f = fopen(p, "rb"); size_t got = 0; char *a, *e;
        if (f) { got = fread(ini, 1, sizeof ini - 1, f); fclose(f); }
        ini[got] = 0;
        a = !strncmp(ini, "name=", 5) ? ini : strstr(ini, "\nname=");
        if (a) {
            a = strchr(a, '=') + 1; e = a + strcspn(a, "\r\n");
            while (a < e && space(*a)) a++;
            while (e > a && space(e[-1])) e--;
            if (e - a >= 3 && e - a < (int)sizeof k->name) { memcpy(k->name, a, (size_t)(e - a)); k->name[e - a] = 0; }
        }
    }
    file_text(k, p, 1, 1 << 20, &t);
    if (t.n) entry(&z, &d, &count, "settings.ini", &t, &now);
    free(t.p);
    snprintf(p, sizeof p, "%s\\problem.txt", cvs2_data_dir());
    file_text(k, p, 0, 1 << 16, &t);
    if (t.n) entry(&z, &d, &count, "problem.txt", &t, &now);
    free(t.p);
    snprintf(p, sizeof p, "%s\\netplay.log", cvs2_data_dir());
    file_text(k, p, 0, 4 << 20, &t);
    if (t.n) entry(&z, &d, &count, "netplay.log", &t, &now);
    left -= t.n; free(t.p);
    n = find_logs(names, 64);
    for (i = (n < LOGS ? n : LOGS) - 1; i >= 0; i--) {                      /* the newest last, so that its [BUILD] line stays; each has its share */
        size_t most = i ? left / (size_t)(i + 1) : left;
        snprintf(p, sizeof p, "%s\\logs\\%s", cvs2_data_dir(), names[i]);
        snprintf(as, sizeof as, "logs/%s", names[i]);
        file_text(k, p, 0, most, &t);
        if (t.n) entry(&z, &d, &count, as, &t, &now);
        left -= t.n < left ? t.n : left; free(t.p);
    }
    cvs2_overlay_video_line(video, sizeof video);
    memset(&t, 0, sizeof t);
    {
        char a[1400];
        snprintf(a, sizeof a, "CvS2 Recomp problem report\n\nversion: %s\nsystem: %s\npicture: %s\nmade: %04d-%02d-%02d %02d:%02d\nlogs: %d of %d\n",
                 cvs2_game_version(), s_build, video, now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, n < LOGS ? n : LOGS, n);
        add(&t, a, strlen(a));
    }
    entry(&z, &d, &count, "system.txt", &t, &now);
    free(t.p);
    end = z.n;
    add(&z, d.p, d.n);
    le(&z, 0x06054B50, 4); le(&z, 0, 4); le(&z, (uint32_t)count, 2); le(&z, (uint32_t)count, 2); le(&z, (uint32_t)d.n, 4); le(&z, (uint32_t)end, 4); le(&z, 0, 2);
    snprintf(dir, sizeof dir, "%s\\reports", cvs2_data_dir());
    CreateDirectoryA(dir, NULL);
    old_reports(dir);
    snprintf(s_zip, sizeof s_zip, "%s\\cvs2-report-%04d%02d%02d-%02d%02d%02d.zip", dir, now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    if (z.bad || d.bad) strcpy(s_why, "no memory");
    else if ((h = CreateFileA(s_zip, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL)) == INVALID_HANDLE_VALUE) snprintf(s_why, sizeof s_why, "the file could not be written (error %lu)", (unsigned long)GetLastError());
    else {
        ok = WriteFile(h, z.p, (DWORD)z.n, &w, NULL) && w == z.n;
        CloseHandle(h);
        if (!ok) { strcpy(s_why, "the disk is full"); DeleteFileA(s_zip); }
    }
    for (i = 0; i < k->n; i++) free(k->s[i]);
    free(k); free(z.p); free(d.p);
    fprintf(stderr, "[REPORT] %s: %d files, %lu bytes\n", ok ? "made" : s_why, count, (unsigned long)w);
    return ok;
}

static void enc(char *o, size_t n, const char *s)
{
    size_t k = strlen(o);
    for (; *s && k + 4 < n; s++) if (alnum(*s) || strchr("-._~", *s)) o[k++] = *s; else k += (size_t)sprintf(o + k, "%%%02X", (unsigned char)*s);
    o[k] = 0;
}
static void show(void)
{
    static char url[4000], body[1200];
    const char *name = strrchr(s_zip, '\\') + 1;
#ifdef _WIN32
    const char *sys = "Windows";
#else
    const char *sys = "Linux";
#endif
    snprintf(body, sizeof body, "**What happened?**\n\n\n**What were you doing just before?** (the mode, the fighters, offline or online)\n\n\n"
             "**The report:** drag `%s` from the folder that opened into this box.\n\nVersion %s, %s\n", name, cvs2_game_version(), sys);
    strcpy(url, NEW_ISSUE "?body="); enc(url, sizeof url, body);
#ifdef _WIN32
    {
        char full[MAX_PATH], a[MAX_PATH + 20];
        if (!GetFullPathNameA(s_zip, sizeof full, full, NULL)) strcpy(full, s_zip);
        snprintf(a, sizeof a, "/select,\"%s\"", full);
        ShellExecuteA(NULL, "open", "explorer.exe", a, NULL, SW_SHOWNORMAL);
        Sleep(700);                                                         /* so the page comes up over the folder, not under it */
        if ((INT_PTR)ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL) <= 32) fprintf(stderr, "[REPORT] no browser opened\n");
    }
#elif !defined(__ANDROID__)
    { extern void port_report_show(const char *zip, const char *url); port_report_show(s_zip, url); }
#endif
}

static DWORD WINAPI report_thread(LPVOID p)
{
    (void)p;
    fprintf(stderr, "[REPORT] the player asked for a problem report\n");
    cvs2_diag_build_line();
    cvs2_diag_now("a problem report");                                      /* where every thread is: a game that hangs tells why */
    cvs2_diag_flush();
    if (!make()) { s_state = 3; return 0; }
    s_state = 2;
    if (!getenv("CVS2_REPORT_QUIET")) show();
    return 0;
}
void cvs2_report_make(void)
{
    HANDLE h;
    if (InterlockedExchange(&s_state, 1) == 1) return;
    if ((h = CreateThread(NULL, 0, report_thread, NULL, 0, NULL)) != NULL) CloseHandle(h); else { strcpy(s_why, "no thread"); s_state = 3; }
}
int cvs2_report_state(void) { return (int)s_state; }
/* For the menu's line: 0 while there is nothing to say. */
int cvs2_report_text(char *out, size_t n)
{
    LONG s = s_state;
    if (!s) return 0;
    if (s == 1) snprintf(out, n, "Collecting the logs...");
    else if (s == 3) snprintf(out, n, "The report could not be made: %s.", s_why);
    else snprintf(out, n, "The report is in data%creports: %s. Write what happened on the page that opened, and drag the file into it.", '\\', strrchr(s_zip, '\\') + 1);
    return 1;
}

/* Did the run before this one crash, or stand still until it was ended? Its log tells. */
int cvs2_report_trouble(void)
{
    static char names[64][64], b[262145];
    char p[MAX_PATH], *l, *e;
    FILE *f;
    int bad = 0, cut;
    if (find_logs(names, 64) < 2) return 0;
    snprintf(p, sizeof p, "%s\\logs\\%s", cvs2_data_dir(), names[1]);
    if ((f = fopen(p, "rb")) == NULL) return 0;
    b[tail(f, b, sizeof b - 1, &cut)] = 0;
    fclose(f);
    for (l = b; *l; l = e + 1) {
        if ((e = strchr(l, '\n')) != NULL) *e = 0;
        if (!strncmp(l, "[CRASH]", 7)) bad = 1;
        if (!strncmp(l, "[FREEZE]", 8)) { if (strstr(l, "again after")) bad = 0; else if (!strncmp(l + 9, "no ", 3)) bad = 1; }
        if (!e) break;
    }
    return bad;
}

/* CVS2_HANG=<frame> (tests): the game stands still from that frame on, as in a player's freeze. */
void cvs2_report_test_hang(uint32_t frame)
{
    static int at = -1;
    if (at < 0) { const char *e = getenv("CVS2_HANG"); at = e ? atoi(e) : 0; }
    while (at && frame >= (uint32_t)at) Sleep(50);
}

#ifdef CVS2_REPORT_TEST                                                     /* cc -DCVS2_REPORT_TEST: cleans a file as ReportText's main does */
#undef fopen
#undef fgets
int main(int c, char **v)
{
    static char l[LINE]; static Seen k; FILE *f = fopen(v[1], "rb");
    if (c > 2 && strlen(v[2]) >= 3) snprintf(k.name, sizeof k.name, "%s", v[2]);
    while (f && fgets(l, LINE / 2, f)) { l[strcspn(l, "\r\n")] = 0; setting(&k, l); clean(&k, l); puts(l); }
    return 0;
}
#endif
