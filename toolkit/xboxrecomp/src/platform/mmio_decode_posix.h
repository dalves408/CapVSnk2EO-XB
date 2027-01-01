/*
 * mmio_decode_posix.h -- trapped MMIO from a SIGSEGV/SIGBUS handler, for
 * whichever processor this is built for: mmio_decode_a64.h on arm64, the
 * Windows x86-64 decoder (mmio_decode.h) on a copy of the ucontext's
 * registers on x86-64 Linux.
 *
 * MMIO_POSIX_TRAP is defined where a decoder exists. mmio_emulate_posix()
 * takes the handler's ucontext_t and returns 1 when the access was serviced
 * and the thread may resume after it.
 */
#ifndef MMIO_DECODE_POSIX_H
#define MMIO_DECODE_POSIX_H

#if !defined(_WIN32) && defined(__aarch64__)
#define MMIO_POSIX_TRAP 1
#include "mmio_decode_a64.h"
#define mmio_emulate_posix   mmio_emulate_a64
#define MMIO_POSIX_PC(uc)    ((uintptr_t)A64_CTX_PC(uc))

#elif defined(__linux__) && defined(__x86_64__)
#define MMIO_POSIX_TRAP 1
#include <ucontext.h>
#include <sys/ucontext.h>
#include "mmio_decode.h"
/* The indexes of gregs[] by number: their names need _GNU_SOURCE before the
 * first system header, which not every includer has. */
#define MMIO_POSIX_PC(uc)    ((uintptr_t)(uc)->uc_mcontext.gregs[16])
static inline int mmio_emulate_posix(ucontext_t *uc, uint32_t off, void *dev,
                                     mmio_read_fn rd, mmio_write_fn wr)
{
    long long *g = (long long *)uc->uc_mcontext.gregs;
    mmio_ctx c;
    int ok;
    c.R8  = g[0]; c.R9  = g[1]; c.R10 = g[2];  c.R11 = g[3];
    c.R12 = g[4]; c.R13 = g[5]; c.R14 = g[6];  c.R15 = g[7];
    c.Rdi = g[8]; c.Rsi = g[9]; c.Rbp = g[10]; c.Rbx = g[11];
    c.Rdx = g[12]; c.Rax = g[13]; c.Rcx = g[14]; c.Rsp = g[15];
    c.Rip = g[16]; c.EFlags = (uint32_t)g[17];
    ok = mmio_emulate(&c, off, dev, rd, wr);
    if (!ok)
        return 0;
    g[0] = c.R8;  g[1] = c.R9;  g[2] = c.R10;  g[3] = c.R11;
    g[4] = c.R12; g[5] = c.R13; g[6] = c.R14;  g[7] = c.R15;
    g[8] = c.Rdi; g[9] = c.Rsi; g[10] = c.Rbp; g[11] = c.Rbx;
    g[12] = c.Rdx; g[13] = c.Rax; g[14] = c.Rcx; g[15] = c.Rsp;
    g[16] = c.Rip; g[17] = (g[17] & ~0xFFFFFFFFll) | c.EFlags;
    return 1;
}
#endif
#endif /* MMIO_DECODE_POSIX_H */
