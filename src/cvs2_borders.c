/* cvs2_borders.c - a picture beside the game's 4:3 picture on a wider screen (from the MvC2 port).
 *
 * The pictures are the PNG, JPG and BMP files in the borders folder beside the exe: this port's own (scripts/make_borders.py)
 * and what the player adds. The choice is settings.ini [display] border, a file name or none; Blaze without one. Not shown while Stretch image is on. Read with WIC. */
#define COBJMACROS
#include <windows.h>
#include <wincodec.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "video/gpu_present.h"

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

#define MAX_BORDERS 64
#define DEFAULT_BORDER "Blaze.png"

static char s_names[MAX_BORDERS][MAX_PATH];   /* file names, sorted */
static char s_shown[MAX_BORDERS][MAX_PATH];   /* without the extension, for the menu */
static int s_count, s_cur = -1;               /* s_cur: -1 none */

static void folder(char *out, size_t n)
{
    char *sl;
    if (!GetModuleFileNameA(NULL, out, (DWORD)n - 16) || (sl = strrchr(out, '\\')) == NULL)
        snprintf(out, n, ".\\borders");
    else
        strcpy(sl, "\\borders");
}

static int cmp(const void *a, const void *b) { return _stricmp((const char *)a, (const char *)b); }

static int is_picture(const char *f)
{
    const char *e = strrchr(f, '.');
    return e && (!_stricmp(e, ".png") || !_stricmp(e, ".jpg") || !_stricmp(e, ".jpeg") || !_stricmp(e, ".bmp"));
}

/* The folder's pictures, alphabetically. */
static void scan(void)
{
    char dir[MAX_PATH], pat[MAX_PATH + 8], own[MAX_BORDERS][MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    int i, nown = 0;
    s_count = 0;
    folder(dir, sizeof dir);
    snprintf(pat, sizeof pat, "%s\\*", dir);
    h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !is_picture(fd.cFileName)) continue;
            if (nown < MAX_BORDERS) snprintf(own[nown++], MAX_PATH, "%s", fd.cFileName);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    qsort(own, (size_t)nown, MAX_PATH, cmp);
    for (i = 0; i < nown && s_count < MAX_BORDERS; i++)
        snprintf(s_names[s_count++], MAX_PATH, "%s", own[i]);
    for (i = 0; i < s_count; i++) {
        char *dot;
        snprintf(s_shown[i], MAX_PATH, "%s", s_names[i]);
        if ((dot = strrchr(s_shown[i], '.')) != NULL) *dot = 0;
    }
}

/* A picture as B8G8R8A8 (straight alpha), or NULL. */
#ifndef _WIN32
extern uint32_t *port_load_picture(const char *path, UINT *w, UINT *h);   /* port/src/win_extra.c */
#define load_picture port_load_picture
#else
static uint32_t *load_picture(const char *path, UINT *w, UINT *h)
{
    IWICImagingFactory *fac = NULL;
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *conv = NULL;
    uint32_t *px = NULL;
    WCHAR wpath[MAX_PATH * 2];
    HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH * 2);
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                                   (void **)&fac))
        && SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(fac, wpath, NULL, GENERIC_READ,
                                                                   WICDecodeMetadataCacheOnDemand, &dec))
        && SUCCEEDED(IWICBitmapDecoder_GetFrame(dec, 0, &frame))
        && SUCCEEDED(IWICImagingFactory_CreateFormatConverter(fac, &conv))
        && SUCCEEDED(IWICFormatConverter_Initialize(conv, (IWICBitmapSource *)frame, &GUID_WICPixelFormat32bppBGRA,
                                                    WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom))
        && SUCCEEDED(IWICFormatConverter_GetSize(conv, w, h)) && *w && *h && *w <= 8192 && *h <= 8192) {
        px = (uint32_t *)malloc((size_t)*w * *h * 4);
        if (px && FAILED(IWICFormatConverter_CopyPixels(conv, NULL, *w * 4, *w * *h * 4, (BYTE *)px))) {
            free(px);
            px = NULL;
        }
    }
    if (conv) IWICFormatConverter_Release(conv);
    if (frame) IWICBitmapFrameDecode_Release(frame);
    if (dec) IWICBitmapDecoder_Release(dec);
    if (fac) IWICImagingFactory_Release(fac);
    if (SUCCEEDED(co)) CoUninitialize();
    return px;
}
#endif

static void ini_path(char *out, size_t n)
{
    extern const char *cvs2_data_dir(void);
    snprintf(out, n, "%s\\settings.ini", cvs2_data_dir());
}

static void apply(void)
{
    char dir[MAX_PATH], path[MAX_PATH * 2];
    UINT w = 0, h = 0;
    uint32_t *px;
    if (s_cur < 0) {
        gpu_present_set_border(NULL, 0, 0);
        fprintf(stderr, "[BORDER] none\n");
        return;
    }
    folder(dir, sizeof dir);
    snprintf(path, sizeof path, "%s\\%s", dir, s_names[s_cur]);
    px = load_picture(path, &w, &h);
    gpu_present_set_border(px, w, h);
    fprintf(stderr, px ? "[BORDER] %s (%ux%u)\n" : "[BORDER] %s could not be read\n", s_names[s_cur], w, h);
    free(px);
}

int cvs2_border_count(void) { return s_count; }
const char *cvs2_border_name(int i) { return i >= 0 && i < s_count ? s_shown[i] : "None"; }
int cvs2_border_current(void) { return s_cur; }

/* -1: none. Saved, and shown at once. */
void cvs2_border_select(int i)
{
    char path[MAX_PATH];
    s_cur = (i >= 0 && i < s_count) ? i : -1;
    ini_path(path, sizeof path);
    WritePrivateProfileStringA("display", "border", s_cur < 0 ? "none" : s_names[s_cur], path);
    apply();
}

/* The menu opened: the player may have added pictures since. */
void cvs2_border_rescan(void)
{
    char keep[MAX_PATH] = "";
    int i;
    if (s_cur >= 0) snprintf(keep, sizeof keep, "%s", s_names[s_cur]);
    scan();
    s_cur = -1;
    for (i = 0; i < s_count; i++) if (keep[0] && !_stricmp(s_names[i], keep)) s_cur = i;
}

void cvs2_border_init(void)
{
    char path[MAX_PATH], want[MAX_PATH];
    int i;
    scan();
    ini_path(path, sizeof path);
    GetPrivateProfileStringA("display", "border", DEFAULT_BORDER, want, sizeof want, path);
    s_cur = -1;
    for (i = 0; i < s_count; i++) if (!_stricmp(s_names[i], want)) s_cur = i;
    apply();
}
