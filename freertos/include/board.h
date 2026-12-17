/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * The boards the FreeRTOS build runs on (FRTOS_BOARD in CMakeLists.txt).
 * Both have the CLINT at 0x0200_0000 and RAM at 0x8000_0000; they differ in
 * the mtime rate, the console and how a run ends.
 *
 * qemu_virt        QEMU's virt machine (rv32): mtime at 10 MHz, NS16550 UART,
 *                  exit through the SiFive test device. mcycle is not a cycle
 *                  count there (it follows host time); minstret is meaningful.
 * nexys_video_tsi  TinyRocketPQCNexysVideoTSIConfig on the Nexys Video, the
 *                  bitstream of the Zephyr board tinyrocket_pqc_nexys_video_tsi:
 *                  core at 50 MHz, mtime at 50 kHz, uart_tsi loads the ELF,
 *                  console and exit through HTIF (tohost/fromhost).
 * nexys_video      the preloaded Nexys Video cores (TinyRocketPQC*NexysVideoConfig,
 *                  make fpga-bitstream): program in the scratchpad from the
 *                  bitstream, console on the SiFive UART (USB-UART J13, 115200),
 *                  core at 50 MHz, mtime at 50 kHz; nothing ends the run, so
 *                  board_exit() prints the end line and waits.
 */

#ifndef BOARD_H
#define BOARD_H

#define BOARD_CLINT_BASE   0x02000000UL
#define BOARD_CLINT_MSIP   (BOARD_CLINT_BASE + 0x0000UL)
#define BOARD_CLINT_MTIMECMP (BOARD_CLINT_BASE + 0x4000UL)
#define BOARD_CLINT_MTIME  (BOARD_CLINT_BASE + 0xBFF8UL)

#if defined(FRTOS_BOARD_QEMU_VIRT)
#define BOARD_NAME         "qemu_virt"
#define BOARD_MTIME_HZ     10000000UL
#define BOARD_CPU_HZ       0UL          /* unknown: mcycle follows host time */
#define BOARD_NS16550_BASE 0x10000000UL
#define BOARD_SIFIVE_TEST  0x00100000UL
#elif defined(FRTOS_BOARD_NEXYS_VIDEO_TSI)
#define BOARD_NAME         "tinyrocket_pqc_nexys_video_tsi"
#define BOARD_MTIME_HZ     50000UL
#define BOARD_CPU_HZ       50000000UL
#define BOARD_HTIF         1
#elif defined(FRTOS_BOARD_NEXYS_VIDEO)
#define BOARD_NAME         "tinyrocket_pqc_nexys_video"
#define BOARD_MTIME_HZ     50000UL
#define BOARD_CPU_HZ       50000000UL
#define BOARD_SIFIVE_UART  0x10020000UL
#define BOARD_UART_BAUD    115200UL
#else
#error "FRTOS_BOARD_* not set (CMakeLists.txt)"
#endif

#ifndef __ASSEMBLER__
/* console.c: one character out; the board's console */
void board_putc(char c);
/* console.c: flush, then end the run (QEMU exits, uart_tsi exits with code) */
void board_exit(int code) __attribute__((noreturn));
#endif

#endif
