#include "platform.h"

void sleep_ms(uint32_t ms) {
    uint64_t ticks_needed = (MTIME_FREQ_HZ / 1000) * (uint64_t)ms;
    uint64_t start = *CLINT_MTIME;
    while ((*CLINT_MTIME - start) < ticks_needed);
}

// Posts a message for hart 0 to print. The acquire/release pair makes sure hart 0 never sees
// full == 1 before the text, and that this hart doesn't overwrite text before hart 0 has printed it
void msg_post(const char *s) {
    while (__atomic_load_n(&MAILBOX->full, __ATOMIC_ACQUIRE));   // Wait for hart 0 to print the previous one

    unsigned i = 0;
    while (s[i] && i < sizeof(MAILBOX->text) - 1) {
        MAILBOX->text[i] = s[i];
        i++;
    }
    MAILBOX->text[i] = '\0';

    __atomic_store_n(&MAILBOX->full, 1, __ATOMIC_RELEASE);
}

// Copies s to p and returns a pointer to the terminating '\0', so calls can be chained
char *append_str(char *p, const char *s) {
    while (*s) {
        *p++ = *s++;
    }
    *p = '\0';
    return p;
}

// Appends v in hex without leading zeros
char *append_hex(char *p, uint64_t v) {
    int shift = 60;
    p = append_str(p, "0x");
    while (shift > 0 && ((v >> shift) & 0xF) == 0) {
        shift -= 4;
    }
    for (; shift >= 0; shift -= 4) {
        *p++ = "0123456789ABCDEF"[(v >> shift) & 0xF];
    }
    *p = '\0';
    return p;
}

// Describes a synchronous exception from mcause, mtval and mepc, e.g.
// "hart 1: store access fault at 0x80000000, mcause 0x7, PC 0x80200150, halting"
void format_fault(char *buf, uintptr_t mcause, uintptr_t mtval, uintptr_t mepc) {
    char *p = append_str(buf, CORE_ID == 0 ? "hart 0: " : "hart 1: ");

    switch (mcause) {
    case 1:  p = append_str(p, "instruction access fault at "); break;
    case 5:  p = append_str(p, "load access fault at ");        break;
    case 7:  p = append_str(p, "store access fault at ");       break;
    default: p = append_str(p, "exception, mtval ");            break;
    }
    p = append_hex(p, mtval);

    p = append_str(p, ", mcause ");
    p = append_hex(p, mcause);
    p = append_str(p, ", PC ");
    p = append_hex(p, mepc);
    append_str(p, ", halting\r\n");
}
