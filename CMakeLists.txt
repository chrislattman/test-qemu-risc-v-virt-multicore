cmake_minimum_required(VERSION 3.27)

# Cross compiler for bare metal RISC-V (must be set before project()).
# See the README for using Ubuntu's riscv64-linux-gnu-gcc instead
set(CMAKE_C_COMPILER riscv64-unknown-elf-gcc)
set(CMAKE_ASM_COMPILER riscv64-unknown-elf-gcc)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

project(baremetal C ASM)

# RV64IMAC (+ Zicsr for the CSR instructions) with the soft-float lp64 ABI, so no FP registers are
# ever used. medany lets code and data live at 0x80000000 (medlow only reaches +/-2GB around 0)
set(ARCH_FLAGS "-march=rv64imac_zicsr -mabi=lp64 -mcmodel=medany")
set(CMAKE_C_FLAGS "${ARCH_FLAGS} -ffreestanding -Wall -Wextra -pedantic")
set(CMAKE_ASM_FLAGS "${ARCH_FLAGS}")
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE MinSizeRel CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_C_FLAGS_DEBUG "-Og -ggdb3")
set(CMAKE_C_FLAGS_MINSIZEREL "-Os -DNDEBUG")

# Memory map (see platform.h): one 2 MB region per hart, plus one shared region, at the start of
# QEMU virt's RAM (0x80000000)
set(CORE0_BASE  0x80000000)
set(CORE1_BASE  0x80200000)
set(SHARED_BASE 0x80400000)
set(REGION_SIZE 0x200000)
add_compile_definitions(
    CORE0_BASE=${CORE0_BASE} CORE1_BASE=${CORE1_BASE}
    SHARED_BASE=${SHARED_BASE} REGION_SIZE=${REGION_SIZE})

# Builds core<core_id>.elf at the start of its private region. Each hart gets its own image, with
# its own code, data and stack
function(add_core_image core_id region_base)
    set(target core${core_id}.elf)
    # Link without the C library or its startup files, using our own startup code and memory layout
    add_executable(${target} startup.S common.c pmp.c core${core_id}.c)
    target_compile_definitions(${target} PRIVATE CORE_ID=${core_id})
    target_link_options(${target} PRIVATE
        -nostdlib -T ${CMAKE_SOURCE_DIR}/linker.ld
        -Wl,--defsym=IMAGE_BASE=${region_base}
        -Wl,--defsym=REGION_BASE=${region_base}
        -Wl,--defsym=REGION_SIZE=${REGION_SIZE})
    set_target_properties(${target} PROPERTIES LINK_DEPENDS ${CMAKE_SOURCE_DIR}/linker.ld)
endfunction()

add_core_image(0 ${CORE0_BASE})
add_core_image(1 ${CORE1_BASE})

# -smp 2: two harts. -bios none: no OpenSBI firmware, so every hart starts in machine mode at
# 0x80000000, where -kernel loads core0.elf. The generic loader device copies core1.elf into hart 1's
# region without starting anything there (hart 0 releases hart 1 into it)
set(QEMU_COMMAND
    qemu-system-riscv64
        -M virt
        -smp 2
        -bios none
        -nographic
        -serial telnet:localhost:5678,server=on,wait=off
        -kernel core0.elf
        -device loader,file=core1.elf)

add_custom_target(qemu
    COMMAND ${QEMU_COMMAND}
    DEPENDS core0.elf core1.elf
    USES_TERMINAL
    VERBATIM
)

add_custom_target(qemu_debug
    COMMAND ${QEMU_COMMAND} -S -s
    DEPENDS core0.elf core1.elf
    USES_TERMINAL
    VERBATIM
)
