#include "platform.h"

// PMP (Physical Memory Protection) is RISC-V's MPU: each hart has its own set of entries (16 on
// QEMU's default CPU), each with an address CSR (pmpaddrN) and a config byte (byte N of pmpcfg0 on
// RV64 for entries 0-7). When several entries match an address, the lowest-numbered one wins.
//
// Normally PMP only restricts S-mode and U-mode, and machine mode can access anything. Setting an
// entry's L (lock) bit makes it apply to machine mode too, and the entry can't be changed again
// until reset. This program runs in machine mode, so every entry here is locked: once set, not even
// this hart's own code can undo them.
//
// Unmatched machine-mode accesses are allowed, so the last entry covers the whole address space
// with no permissions. The result is a whitelist: anything not allowed by an earlier entry faults

// pmpcfg byte fields
#define PMP_R            0x01
#define PMP_W            0x02
#define PMP_X            0x04
#define PMP_NAPOT        0x18  // A = 3: naturally aligned power-of-two region
#define PMP_L            0x80  // Locked: applies to machine mode, read-only until reset

// pmpaddr for a NAPOT region: the address bits above the size, then a 0, then all ones below it
// (size must be a power of two, at least 8 bytes, and base must be aligned to it)
#define PMP_NAPOT_ADDR(base, size) ((((uintptr_t)(base)) >> 2) | (((uintptr_t)(size) >> 3) - 1))
#define PMP_ALL_ADDR     (~(uintptr_t)0)  // NAPOT with every bit set covers the whole address space

#define PMP_CFG(entry, bits) ((uintptr_t)(bits) << (8 * (entry)))

// Devices only hart 0 uses
#define PLIC_BASE        0x0C000000
#define PLIC_SIZE        0x400000    // Covers priorities, enables and context 0's threshold/claim
#define UART0_BASE       0x10000000
#define UART0_SIZE       0x100

_Static_assert((REGION_SIZE & (REGION_SIZE - 1)) == 0, "NAPOT regions must be a power of two");

#define write_csr(csr, val) asm volatile("csrw " #csr ", %0" :: "r"(val) : "memory")

void pmp_init(void) {
    uintptr_t cfg = 0;

    // Entry 0: this hart's own region (code, data, stack)
    write_csr(pmpaddr0, PMP_NAPOT_ADDR(OWN_BASE, REGION_SIZE));
    cfg |= PMP_CFG(0, PMP_L | PMP_NAPOT | PMP_R | PMP_W | PMP_X);

    // Entry 1: the shared region (mailbox), not executable
    write_csr(pmpaddr1, PMP_NAPOT_ADDR(SHARED_BASE, REGION_SIZE));
    cfg |= PMP_CFG(1, PMP_L | PMP_NAPOT | PMP_R | PMP_W);

    // Entry 2: the CLINT (mtime for sleep_ms, and the software interrupt registers)
    write_csr(pmpaddr2, PMP_NAPOT_ADDR(CLINT_BASE, CLINT_SIZE));
    cfg |= PMP_CFG(2, PMP_L | PMP_NAPOT | PMP_R | PMP_W);

#if CORE_ID == 0
    // Entries 3 and 4: the PLIC and the UART, which only hart 0 uses
    write_csr(pmpaddr3, PMP_NAPOT_ADDR(PLIC_BASE, PLIC_SIZE));
    cfg |= PMP_CFG(3, PMP_L | PMP_NAPOT | PMP_R | PMP_W);
    write_csr(pmpaddr4, PMP_NAPOT_ADDR(UART0_BASE, UART0_SIZE));
    cfg |= PMP_CFG(4, PMP_L | PMP_NAPOT | PMP_R | PMP_W);
#endif

    // Entry 7: everything else, including the other hart's region, with no permissions
    write_csr(pmpaddr7, PMP_ALL_ADDR);
    cfg |= PMP_CFG(7, PMP_L | PMP_NAPOT);

    // Turn all the entries on at once (entries 5 and 6, and 3 and 4 on hart 1, stay off)
    write_csr(pmpcfg0, cfg);
}
