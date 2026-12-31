/* cvs2_host.c - small host-side pieces the renderer and the diagnostics call. The renderer (gpu_backend.c) and the
 * freeze/crash reports (cvs2_diag.c) come from the MvC2 port; its lobby is not part of this project yet, so its
 * hooks are answered here with "off". */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cvs2_icons.h"

const char *cvs2_data_dir(void)
{
    static char dir[MAX_PATH];
    if (!dir[0]) {
        char *slash;
        const char *own = getenv("CVS2_DATA_DIR");
        /* RecompLauncher (recomplauncher.com/sdk): everything goes in its recompdata folder, which it names, and which the game and Setup
         * Insignia also find when they are started without it. Else "data" beside the exe. */
        if (!own || !*own) own = getenv("RECOMPLAUNCHER_DATA");
        if (own && *own && strlen(own) < MAX_PATH - 40) strcpy(dir, own);
        else if (GetModuleFileNameA(NULL, dir, MAX_PATH - 16) && (slash = strrchr(dir, '\\')) != NULL) {
            strcpy(slash, "\\recompdata");
            if (!(GetFileAttributesA(dir) != INVALID_FILE_ATTRIBUTES)) strcpy(slash, "\\data");
        }
        else strcpy(dir, ".\\data");
        CreateDirectoryA(dir, NULL);
    }
    return dir;
}



const uint32_t *cvs2_icons_for(const Nv2aBatch *b, const uint8_t *mem, unsigned frame, unsigned *serial,
                               float *du, float *dv, float *scale)
{
    (void)b; (void)mem; (void)frame; (void)serial; (void)du; (void)dv; (void)scale;
    return NULL;
}
