/* Bring-up probe: says when a chosen guest function runs, with its registers and stack arguments.
 * Put in by  CVS2_PROBES=17CCF0,... py -3.12 scripts/patch_gen.py usa ; a normal build has no calls to it. */
#include "recomp_types.h"
#include <stdio.h>
#include <windows.h>
void cvs2_probe(uint32_t va)
{
    static struct { uint32_t va; unsigned n; } t[64];
    int i;
    for (i = 0; i < 63 && t[i].va && t[i].va != va; i++) ;
    t[i].va = va;
    if (t[i].n++ < 40 || (t[i].n & (t[i].n - 1)) == 0)
        fprintf(stderr, "[PROBE] %06X #%u t=%lu eax %08X ecx %08X edx %08X esi %08X edi %08X | from %08X (%08X %08X %08X %08X) stage %d\n",
                va, t[i].n, GetTickCount() % 1000000, g_eax, g_ecx, g_edx, g_esi, g_edi,
                MEM32(g_esp), MEM32(g_esp + 4), MEM32(g_esp + 8), MEM32(g_esp + 12), MEM32(g_esp + 16), (int)(int8_t)MEM8(0x5EE1B0));
}
