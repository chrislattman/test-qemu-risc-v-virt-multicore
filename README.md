# Bare metal C example for QEMU RISC-V "virt" machine with two harts (RV64IMAC)

A two-hart version of [test-qemu-risc-v-virt](../test-qemu-risc-v-virt). Each hart runs its own image from its own private 2 MB region of RAM, and locks its own PMP (Physical Memory Protection, RISC-V's MPU) so it can only access its own region, a shared region and the devices it uses. If either hart touches the other hart's region, it gets an access fault, even in machine mode.

- Hart 0 owns the UART and the PLIC. It runs the same Hello/World loop and interrupt cascade as the single-hart version, starts hart 1, and prints hart 1's messages.
- Hart 1 uses no peripherals except the CLINT timer. It posts a message to a mailbox in the shared region every 3 seconds, and hart 0 prints it after each loop iteration (every 2 seconds), so hart 1's messages can appear up to 2 seconds late.

## Prerequisites

```
sudo apt install gcc-riscv64-unknown-elf qemu-system-riscv cmake gdb-multiarch
```

## Build and run

```
cmake -S . -B build
cmake --build build --target qemu       # connect with `telnet localhost 5678`
cmake --build build --target qemu_debug # debug
```

Add `-DCMAKE_BUILD_TYPE=Debug` for a `-Og -ggdb3` build, which skips the interrupts and sleeps like the single-hart version. `qemu_debug` starts QEMU paused with a GDB server on `localhost:1234`. The VS Code "C: Remote Attach" configuration loads both images' symbols (`add-symbol-file` for `core1.elf`), and each hart shows up as a thread. It also sets `scheduler-locking step`, so stepping one hart keeps the other halted. Otherwise GDB resumes both harts for every step, and a breakpoint on the other hart can cut the step short. Continue still resumes both. QEMU has no non-stop mode, so whenever one hart is stopped, the other is too. From the command line: `gdb-multiarch build/core0.elf -ex "add-symbol-file build/core1.elf" -ex "target remote :1234"`.

If either hart touches the other hart's region, it reports the fault and halts, for example:

```
hart 1: store access fault at 0x80000000, mcause 0x7, PC 0x802002AC, halting
```

## Memory map and PMP entries

| Region | Address | Contents | PMP entry |
|---|---|---|---|
| Hart 0 | 0x80000000 | `core0.elf` (QEMU starts every hart here), its stack | Hart 0: entry 0, RWX |
| Hart 1 | 0x80200000 | `core1.elf`, its stack | Hart 1: entry 0, RWX |
| Shared | 0x80400000 | The mailbox | Both: entry 1, RW |
| CLINT | 0x02000000 | `mtime`, software interrupts | Both: entry 2, RW |
| PLIC | 0x0C000000 | Interrupt controller | Hart 0: entry 3, RW |
| UART | 0x10000000 | NS16550A | Hart 0: entry 4, RW |
| Everything else | | | Both: entry 7, no access |

The addresses are set in `CMakeLists.txt`, which passes them to both the compiler and the linker (`linker.ld` asserts that each image, including its stack, fits in its region). Hart 0's `pmpcfg0` ends up as `0x9800009B9B9B9B9F`, where each byte is one entry's configuration: `0x9F` is locked + NAPOT + RWX, `0x9B` is locked + NAPOT + RW, and `0x98` (entry 7) is locked + NAPOT with no permissions.

## How it works

- **Two images.** `core0.elf` and `core1.elf` are built from the same `startup.S`, `common.c` and `pmp.c`, plus `core0.c` or `core1.c`, with `CORE_ID` set to 0 or 1. Each image has its own copy of every global and its own stack, all inside its own region. This is the same AMP layout as the Zynq UltraScale+ projects, where each core runs its own application.
- **Starting hart 1.** With `-bios none`, QEMU starts every hart at 0x80000000, which is `core0.elf`. Hart 1 waits in `park_hart1` (in `startup.S`) until hart 0 sets hart 1's CLINT software interrupt, then jumps to `core1.elf` at 0x80200000. This plays the part of PSCI `CPU_ON` on Arm (with OpenSBI, it would be the SBI HSM `hart_start` call). The `-device loader,file=core1.elf` option only copies hart 1's image into memory; it doesn't start anything.
- **One PMP per hart.** Each hart has its own `pmpcfg`/`pmpaddr` CSRs, and each hart sets its own in `pmp_init` (`pmp.c`). When several entries match an address, the lowest-numbered one wins, so entry 7, which covers the whole address space with no permissions, only applies to addresses no earlier entry allows. The protection is a whitelist: nothing allows the other hart's region.
- **Locked entries.** Normally PMP only restricts supervisor and user mode, and machine mode can access anything. Every entry here is locked (the L bit), which makes it apply to machine mode too, and makes it read-only until reset. So once a hart has locked its PMP, not even its own code can undo the protection.
- **The mailbox.** `msg_post` and `print_mailbox` use acquire/release atomics on the `full` flag so the text is always written before the flag is set, and read after it's seen.
- **Faults** go to `trap_entry` in `startup.S`, which passes `mcause`, `mtval` (the faulting address) and `mepc` to `handle_trap`. Hart 0 prints the fault itself; hart 1 posts it to the mailbox.

## Limitations

- **Locked entries can't be changed until reset.** That's what makes this enforceable in machine mode, but it also means the memory map is fixed once each hart starts. For protection that can change at run time, run the application code in supervisor or user mode and leave the entries unlocked, so a machine-mode monitor (like OpenSBI) can change them. In supervisor mode, each hart could also use its own Sv39 page tables (`satp`), like the Arm version's MMU.
- **PMP regions must be naturally aligned powers of two** (NAPOT), or be defined by a pair of entries with top-of-range (TOR) addressing. QEMU gives each hart 16 entries.
- **Hart 1 briefly runs in hart 0's region.** It waits in `park_hart1`, which is in `core0.elf`, and it leaves before locking its own PMP (which would stop it running from there). It only uses CSRs and the CLINT while it waits.
- **The PMP only checks the harts' own accesses.** DMA from devices isn't checked (that needs an IOPMP or IOMMU).
- **QEMU doesn't model caches**, so it can't catch a cache-related bug that would show up on real hardware.
- **Debug builds spin.** Hart 1 waits in `msg_post` for hart 0 to empty the mailbox, and `sleep_ms` busy-waits, so each QEMU vCPU uses a full host core.

## Notes

- QEMU's default `rv64` CPU implements many more extensions than RV64IMAC. That doesn't matter, since the compiler only emits RV64IMAC instructions (check with `riscv64-unknown-elf-objdump -d build/core0.elf`)
- If you want to read UART messages from a /dev file, replace the `-serial` option in `CMakeLists.txt` with `-serial pty`, then run `screen /dev/pts/?` where ? is the value given by QEMU
- The linker warns that each image "has a LOAD segment with RWX permissions". That's expected, since `linker.ld` puts code and data in one segment, as in the single-hart version
- See [test-qemu-risc-v-virt](../test-qemu-risc-v-virt) for how the code maps to the Arm version, and for the compiler flags you'd need with Ubuntu's `riscv64-linux-gnu-gcc` instead
