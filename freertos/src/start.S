/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Reset entry at 0x8000_0000. The loader (QEMU, or uart_tsi over UART-TSI)
 * has already put .text and .data into RAM, so nothing is copied; .bss is
 * cleared here. The TSI boot ROM wakes the core with a software interrupt,
 * so msip is cleared before anything else.
 */

#include "board.h"

	.section .text.start, "ax"
	.globl _start
_start:
	csrw	mie, zero
	csrci	mstatus, 0x8			/* MIE off until the scheduler starts */

	.option push
	.option norelax
	la	gp, __global_pointer$
	.option pop
	la	sp, __boot_stack_top

	li	t0, BOARD_CLINT_MSIP
	sw	zero, 0(t0)

	/* every trap goes to the FreeRTOS port (direct mode); bare metal: fatal */
#if FRTOS_NO_KERNEL
	la	t0, bare_trap
#else
	la	t0, freertos_risc_v_trap_handler
#endif
	csrw	mtvec, t0

	la	t0, __bss_start
	la	t1, __bss_end
1:	bgeu	t0, t1, 2f
	sw	zero, 0(t0)
	addi	t0, t0, 4
	j	1b
2:
	call	main
	call	board_exit			/* main() only returns on failure */
3:	j	3b
