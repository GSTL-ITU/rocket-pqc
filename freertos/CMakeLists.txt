# SPDX-License-Identifier: Apache-2.0
#
# FreeRTOS build of the PQC known-answer tests, for comparison with the
# Zephyr app (app/). Same compiler and C library as Zephyr (the Zephyr SDK's
# riscv64-zephyr-elf GCC with picolibc, cmake/zephyr-sdk.cmake), same PQC
# sources and defines (app/pqc/pqc_sources.cmake), same digest check; only
# the kernel differs.
#
#   cmake -S freertos -B build/freertos-qemu_virt -G Ninja -DFRTOS_BOARD=qemu_virt
#   ninja -C build/freertos-qemu_virt          (make freertos-build does both)

cmake_minimum_required(VERSION 3.20)
set(CMAKE_TOOLCHAIN_FILE ${CMAKE_CURRENT_LIST_DIR}/cmake/zephyr-sdk.cmake)
project(rocket_pqc_freertos C ASM)

set(FRTOS_BOARD qemu_virt CACHE STRING "qemu_virt, nexys_video_tsi or nexys_video (include/board.h)")
set(FRTOS_RAM_KIB 512 CACHE STRING "RAM length in KiB; the link fails if the image does not fit")
set(FRTOS_PQC_OPT -O3 CACHE STRING "optimization flag of the PQC library (CONFIG_APP_PQC_OPTIMIZATION)")
set(FRTOS_OPT -Os CACHE STRING "optimization flag of the kernel and the app (Zephyr: -Os)")
set(FRTOS_PQC_STACK_KIB 64 CACHE STRING "stack of the PQC task in KiB (Zephyr's main stack: 64; ML-DSA-44 sign uses 52.9)")
option(FRTOS_PQC_MLDSA "include ML-DSA-44 (CONFIG_APP_PQC_MLDSA)" ON)
option(FRTOS_TIME_SLICING "configUSE_TIME_SLICING" ON)
option(FRTOS_ASSERT "configASSERT (Zephyr's CONFIG_ASSERT is off)" OFF)
option(FRTOS_NO_KERNEL "bare-metal reference: no kernel, the tests run in main() (src/bare.c)" OFF)

string(TOUPPER ${FRTOS_BOARD} board_upper)
set(KERNEL ${CMAKE_CURRENT_LIST_DIR}/../lib/FreeRTOS-Kernel)
set(PORT ${KERNEL}/portable/GCC/RISC-V)
set(APP_PQC ${CMAKE_CURRENT_LIST_DIR}/../app/pqc)

# flags for everything: the ISA and ABI of the Zephyr builds (rv32imac, ilp32)
set(arch_flags -march=rv32imac_zicsr_zifencei -mabi=ilp32)
set(common_defs FRTOS_BOARD_${board_upper}
    FRTOS_TIME_SLICING=$<BOOL:${FRTOS_TIME_SLICING}>
    FRTOS_ASSERT=$<BOOL:${FRTOS_ASSERT}>
    FRTOS_PQC_MLDSA=$<BOOL:${FRTOS_PQC_MLDSA}>
    FRTOS_PQC_STACK_BYTES=${FRTOS_PQC_STACK_KIB}*1024
    FRTOS_NO_KERNEL=$<BOOL:${FRTOS_NO_KERNEL}>)
add_library(common INTERFACE)
# the code-generation flags of the Zephyr build (its compile_commands.json, v4.5.0)
target_compile_options(common INTERFACE ${arch_flags} -mcmodel=medlow -std=c17 -g
    -fno-strict-aliasing -fno-common -fno-pic -fno-pie -fno-asynchronous-unwind-tables
    -fno-reorder-functions -fno-defer-pop -ffunction-sections -fdata-sections -Wall)
target_compile_definitions(common INTERFACE ${common_defs})
target_include_directories(common INTERFACE include ${KERNEL}/include ${PORT}
    ${PORT}/chip_specific_extensions/RISCV_MTIME_CLINT_no_extensions)

# kernel: the files the configuration needs (no timers, no event groups, no heap)
add_library(freertos_kernel STATIC
    ${KERNEL}/tasks.c ${KERNEL}/queue.c ${KERNEL}/list.c
    ${PORT}/port.c ${PORT}/portASM.S)
target_link_libraries(freertos_kernel PRIVATE common)
target_compile_options(freertos_kernel PRIVATE ${FRTOS_OPT})

# PQC harnesses: one static library per scheme, as in app/CMakeLists.txt
include(${APP_PQC}/pqc_sources.cmake)
set(schemes mlkem768)
if(FRTOS_PQC_MLDSA)
  list(APPEND schemes mldsa44)
endif()
foreach(scheme ${schemes})
  add_library(pqc_${scheme} STATIC ${PQC_${scheme}_SRCS})
  target_link_libraries(pqc_${scheme} PRIVATE common)
  target_compile_options(pqc_${scheme} PRIVATE ${FRTOS_PQC_OPT})
  target_include_directories(pqc_${scheme} PRIVATE ${PQC_BENCH_DIR} pqc)
  target_compile_definitions(pqc_${scheme} PRIVATE ${PQC_${scheme}_DEFS} RUNS=1
      "BENCH_PLATFORM=\"bench_freertos.h\""
      main=pqc_${scheme}_main randombytes=pqc_${scheme}_randombytes)
endforeach()

# the image; bare metal: no kernel, and the boot stack is the tests' stack
if(FRTOS_NO_KERNEL)
  math(EXPR FRTOS_BOOT_STACK "${FRTOS_PQC_STACK_KIB} * 1024")
  set(app_main src/bare.c)
else()
  set(FRTOS_BOOT_STACK 2048)
  set(app_main src/main.c)
endif()
configure_file(link.ld.in ${CMAKE_CURRENT_BINARY_DIR}/link.ld @ONLY)
add_executable(freertos.elf src/start.S ${app_main} src/console.c src/pqc_kat.c)
target_link_libraries(freertos.elf PRIVATE common)
if(NOT FRTOS_NO_KERNEL)
  target_link_libraries(freertos.elf PRIVATE freertos_kernel)
endif()
foreach(scheme ${schemes})
  target_link_libraries(freertos.elf PRIVATE pqc_${scheme})
endforeach()
target_compile_options(freertos.elf PRIVATE ${FRTOS_OPT})
target_include_directories(freertos.elf PRIVATE ${APP_PQC})
# integer-only printf (picolibc.specs maps vfprintf to __i_vfprintf), as
# Zephyr's cbprintf without CONFIG_CBPRINTF_FP_SUPPORT; the default (double)
# printf adds ~7 KB that the Zephyr image does not have
target_link_options(freertos.elf PRIVATE ${arch_flags} --specs=picolibc.specs
    -DPICOLIBC_INTEGER_PRINTF_SCANF -nostartfiles
    -T${CMAKE_CURRENT_BINARY_DIR}/link.ld -Wl,--gc-sections -Wl,-Map=freertos.map
    -Wl,--print-memory-usage)
set_target_properties(freertos.elf PROPERTIES LINK_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/link.ld)
add_custom_command(TARGET freertos.elf POST_BUILD
    COMMAND ${CMAKE_SIZE} -A freertos.elf > freertos.size
    COMMAND ${CMAKE_SIZE} freertos.elf)
