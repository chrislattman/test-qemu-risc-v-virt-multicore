#ifndef PLATFORM_H
#define PLATFORM_H

// --- Memory map ---
// CORE0_BASE, CORE1_BASE, SHARED_BASE and REGION_SIZE come from CMakeLists.txt, which also passes
// them to the linker. Each region is 2 MB, so each fits one NAPOT PMP entry:
//
//   0x80000000  CORE0_BASE   Hart 0: core0.elf (QEMU starts every hart here), its stack
//   0x80200000  CORE1_BASE   Hart 1: core1.elf, its stack
//   0x80400000  SHARED_BASE  Shared by both harts: the mailbox
//
// Each hart's PMP allows only its own region, the shared region and the devices it uses, so any
// access to the other hart's region is an access fault (see pmp.c)
#if CORE_ID == 0
#define OWN_BASE   CORE0_BASE
#else
#define OWN_BASE   CORE1_BASE
#endif

// --- CLINT (QEMU virt Memory Map) ---
// The Core-Local Interruptor provides each hart's timer and machine software interrupt
#define CLINT_BASE       0x02000000
#define CLINT_SIZE       0x10000
#define CLINT_MSIP_OFFSET(hart) (4 * (hart))  // Hart's software interrupt pending register
#define CLINT_MTIME_OFFSET      0xBFF8        // Free-running timer, shared by all harts

#define MIP_MSIP         (1 << 3)              // Machine software interrupt pending (mip/mie bit)

#ifndef __ASSEMBLER__

#include <stdint.h>

#define CLINT_MSIP(hart) ((volatile uint32_t *)(CLINT_BASE + CLINT_MSIP_OFFSET(hart)))
#define CLINT_MTIME      ((volatile uint64_t *)(CLINT_BASE + CLINT_MTIME_OFFSET))

// QEMU virt's mtime frequency (the device tree's timebase-frequency). Unlike cntfrq_el0 on Arm,
// there's no CSR to read it from
#define MTIME_FREQ_HZ    10000000

// --- Mailbox ---
// Only hart 0 touches the UART, so hart 1 posts its messages here and hart 0 prints them.
// It holds one message at a time: hart 1 waits until hart 0 has printed the previous one
struct mailbox {
    uint32_t full;   // 1 while text holds a message hart 0 hasn't printed yet
    char text[124];
};
#define MAILBOX ((struct mailbox *)(uintptr_t)SHARED_BASE)

// pmp.c
void pmp_init(void);

// common.c
void sleep_ms(uint32_t ms);
void msg_post(const char *s);
char *append_str(char *p, const char *s);
char *append_hex(char *p, uint64_t v);
void format_fault(char *buf, uintptr_t mcause, uintptr_t mtval, uintptr_t mepc);

#endif // __ASSEMBLER__

#endif
