/*
 * recomp_exit_hook.c - the hooks a window (or the kernel's exit paths) runs
 * before ExitProcess (recomp_exit_hook.h).
 */
#include "recomp_exit_hook.h"

#include <stddef.h>

/* Up to four hooks: the kernel's missing-file summary registers itself lazily
 * (on the first miss), and a game's debug kit registers at start-up; one slot
 * let the later of the two silently replace the other. Slots are filled once
 * and never cleared; a reader sees a slot as NULL or as the stored hook. */
#define RECOMP_EXIT_HOOKS 4
static recomp_exit_hook_fn volatile s_hooks[RECOMP_EXIT_HOOKS];

void recomp_exit_hook_set(recomp_exit_hook_fn fn)
{
    int i;
    if (fn == NULL)
        return;
    for (i = 0; i < RECOMP_EXIT_HOOKS; i++) {
        if (s_hooks[i] == fn)
            return;                     /* already registered */
        if (s_hooks[i] == NULL) {
            s_hooks[i] = fn;
            return;
        }
    }
}

void recomp_exit_hook_run(const char *why)
{
    int i;
    for (i = 0; i < RECOMP_EXIT_HOOKS; i++) {
        recomp_exit_hook_fn fn = s_hooks[i];
        if (fn != NULL)
            fn(why);
    }
}
