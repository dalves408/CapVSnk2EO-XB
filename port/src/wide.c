/* wide.c - port/include/port_wide.h. */
#include <windows.h>
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

int GetWindowTextW(HWND h, WCHAR *out, int n)
{
    char t[1200];
    if (n <= 0) return 0;
    if (port_get_text(h, t, sizeof t) <= 0) { out[0] = 0; return 0; }
    return (int)port_a2w(t, out, (size_t)n);
}
BOOL SetWindowTextW(HWND h, const WCHAR *w) { char t[1200]; port_w2a(w, t, sizeof t); return port_set_text(h, t); }

DWORD GetEnvironmentVariableW(const WCHAR *name, WCHAR *out, DWORD n)
{
    char a[200]; const char *v;
    port_w2a(name, a, sizeof a);
    if (!(v = getenv(a)) || !n) return 0;
    if (strlen(v) >= n) return (DWORD)strlen(v) + 1;                    /* too long, as Windows says it (in bytes: never too small) */
    return (DWORD)port_a2w(v, out, n);
}

/* What it is called from: the folder of the game's own settings, which is there. */
DWORD GetFullPathNameA(LPCSTR p, DWORD n, LPSTR out, LPSTR *file)
{
    char cwd[1024]; int k;
    if (file) *file = NULL;
    if (*p == '/') k = snprintf(out, n, "%s", p);
    else { if (!getcwd(cwd, sizeof cwd)) return 0; k = snprintf(out, n, "%s/%s", cwd, p); }
    return k > 0 && (DWORD)k < n ? (DWORD)k : 0;
}

/* A key by its Windows number, as this keyboard has it. */
int port_key_name(int vk, char *out, size_t n)
{
    extern int xbox_InputSdlKeyToVk(int key);
    int i;
    for (i = 4; i < SDL_SCANCODE_COUNT; i++) {
        SDL_Keycode k = SDL_GetKeyFromScancode((SDL_Scancode)i, SDL_KMOD_NONE, false);
        const char *s;
        if (!k || xbox_InputSdlKeyToVk((int)k) != vk) continue;
        if (!(s = SDL_GetKeyName(k)) || !*s) continue;
        snprintf(out, n, "%s", s);
        return 1;
    }
    return 0;
}
