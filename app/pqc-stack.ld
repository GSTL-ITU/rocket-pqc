/* SPDX-License-Identifier: Apache-2.0 */
/*
 * RAM_SECTIONS snippet: the PQC user thread's 64 KiB stack (src/pqc_user.c)
 * first in RAM, right after the code region, which the PMP's power-of-two
 * alignment already ends on a 64 KiB boundary. In .noinit it would need a
 * 64 KiB aligned slot of its own behind the data and leave a gap of up to
 * 64 KiB: this way Zephyr + U-mode fits the 256 KiB core. app/stacks-range.ld
 * starts the user-stack range here.
 */
pqc_stack (NOLOAD) : ALIGN(65536)
{
	app_pqc_stack_start = .;
	KEEP(*(.pqc_stack))
	app_pqc_stack_end = .;
} > RAM
