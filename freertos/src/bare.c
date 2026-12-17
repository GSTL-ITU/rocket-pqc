/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Bare-metal reference (-DFRTOS_NO_KERNEL=ON): the FreeRTOS build without the
 * kernel. main() runs the PQC known-answer tests on the boot stack (the size
 * of the PQC task's stack), with interrupts off: no tick, no scheduler. Same
 * compiler, flags, C library, console and digest check as the FreeRTOS image,
 * so the two differ only by the kernel.
 */

#include <stdint.h>
#include "board.h"
#include "console.h"
#include "pqc_kat.h"

extern char __boot_stack_bottom[], __boot_stack_top[];

/* fill the unused part of the stack, to find its high-water mark afterwards */
static void __attribute__((noinline)) stack_fill(void)
{
	char *sp = __builtin_frame_address(0);

	for (char *p = __boot_stack_bottom; p < sp - 256; p++) {
		*p = (char)0xa5;
	}
}

static unsigned int stack_used(void)
{
	char *p = __boot_stack_bottom;

	while (p < __boot_stack_top && *p == (char)0xa5) {
		p++;
	}
	return (unsigned int)(__boot_stack_top - p);
}

int main(void)
{
	unsigned long misa;

	__asm__ volatile("csrr %0, misa" : "=r"(misa));
	cprintf("*** Booting bare metal (no kernel) ***\n");
	cprintf("rocket-pqc: hello from %s\n", BOARD_NAME);
	cprintf("rocket-pqc: misa 0x%08lx\n", misa);

	stack_fill();
	int ret = pqc_kat();

	cprintf("rocket-pqc: main stack %u of %u bytes used\n", stack_used(),
		(unsigned int)(__boot_stack_top - __boot_stack_bottom));
	board_exit(ret != 0);
}

/* mtvec (start.S): any trap is fatal here, interrupts are never enabled */
void __attribute__((aligned(4))) bare_trap(void)
{
	unsigned long mcause, mepc, mtval;

	__asm__ volatile("csrr %0, mcause" : "=r"(mcause));
	__asm__ volatile("csrr %0, mepc" : "=r"(mepc));
	__asm__ volatile("csrr %0, mtval" : "=r"(mtval));
	cprintf("FATAL: exception mcause %lu mepc 0x%08lx mtval 0x%08lx\n", mcause, mepc, mtval);
	board_exit(4);
}
