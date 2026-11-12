// Hart 1: uses no peripherals except the CLINT timer. It posts its messages to the mailbox in the
// shared region, and hart 0 prints them
#include "platform.h"

// Called from trap_entry in startup.S. Hart 1 never enables interrupts, so only synchronous
// exceptions (e.g. an access fault from the PMP) get here: report it and halt
void handle_trap(uintptr_t mcause, uintptr_t mtval, uintptr_t mepc) {
    char buf[124];
    format_fault(buf, mcause, mtval, mepc);
    msg_post(buf);
    while (1) asm volatile("wfi");
}

void main_app(void) {
    pmp_init();
    msg_post("hart 1: PMP locked\r\n");

    while (1) {
        msg_post("Hello from hart 1\r\n");
#ifdef NDEBUG
        sleep_ms(3000);
#endif
    }
}
