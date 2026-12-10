/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * PMP map of a user thread, from Zephyr's per-thread copy of the U-mode
 * entries (struct _thread_arch) and, for the locked global slots, from the
 * CSRs themselves. Zephyr's own dump (arch/riscv/core/pmp.c, PMP_DEBUG_DUMP)
 * is compiled out, and in the fatal error handler the CSRs already hold the
 * kernel's entries again, so they cannot be read directly.
 *
 * Slot layout of Zephyr 4.5 with userspace (arch/riscv/core/pmp.c):
 *   [0, s)            global: ROM (R-X) and, with HW stack protection, the IRQ stack guard
 *   s                 the thread's stack (one NAPOT slot: power-of-two alignment)
 *   (s, end)          the partitions of the thread's memory domain
 *   SLOTS-2           user-mode blocker: whole address space, no access (only in U-mode)
 *   SLOTS-1           data execution prevention: whole address space R W, locked
 */

#include <stdint.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/arch/riscv/csr.h>

#include "pmp_dump.h"

/* the stack must take exactly one slot for the layout above */
BUILD_ASSERT(IS_ENABLED(CONFIG_PMP_POWER_OF_TWO_ALIGNMENT),
	     "pmp_dump assumes one NAPOT slot per thread stack");
BUILD_ASSERT(CONFIG_PMP_SLOTS <= 16, "pmp_dump reads at most 16 pmpaddr CSRs");

#define PMP_R     0x01
#define PMP_W     0x02
#define PMP_X     0x04
#define PMP_A_OFF 0
#define PMP_A_TOR 1
#define PMP_A_NA4 2
#define PMP_A_NAPOT 3
#define PMP_L     0x80

static unsigned long read_pmpaddr(unsigned int i)
{
	switch (i) {
	case 0: return csr_read(pmpaddr0);
	case 1: return csr_read(pmpaddr1);
	case 2: return csr_read(pmpaddr2);
	case 3: return csr_read(pmpaddr3);
	case 4: return csr_read(pmpaddr4);
	case 5: return csr_read(pmpaddr5);
	case 6: return csr_read(pmpaddr6);
	case 7: return csr_read(pmpaddr7);
#if CONFIG_PMP_SLOTS > 8
	case 8: return csr_read(pmpaddr8);
	case 9: return csr_read(pmpaddr9);
	case 10: return csr_read(pmpaddr10);
	case 11: return csr_read(pmpaddr11);
	case 12: return csr_read(pmpaddr12);
	case 13: return csr_read(pmpaddr13);
	case 14: return csr_read(pmpaddr14);
	case 15: return csr_read(pmpaddr15);
#endif
	default: return 0;
	}
}

static void print_slot(unsigned int i, uint8_t cfg, unsigned long addr, unsigned long prev,
		       const char *what)
{
	static const char *const mode[] = { "OFF  ", "TOR  ", "NA4  ", "NAPOT" };
	unsigned int a = (cfg >> 3) & 3;
	uint64_t start = 0, end = 0;
	bool all = false;

	switch (a) {
	case PMP_A_TOR:
		start = (uint64_t)prev << 2;
		end = (uint64_t)addr << 2;
		break;
	case PMP_A_NA4:
		start = (uint64_t)addr << 2;
		end = start + 4;
		break;
	case PMP_A_NAPOT:
		/*
		 * Zephyr writes all ones for "everything". The core keeps only the
		 * pmpaddr bits it implements (Rocket: 29:0, i.e. 0x3fffffff), which
		 * still encodes a region of at least 4 GiB.
		 */
		if (addr == ~0UL) {
			all = true;
		} else {
			unsigned long m = addr ^ (addr + 1); /* trailing ones and the 0 above them */

			start = (uint64_t)(addr & ~(m >> 1)) << 2;
			end = start + ((uint64_t)m + 1) * 4;
			all = (start == 0 && end >= (1ULL << 32));
		}
		break;
	default:
		break;
	}

	printk("  pmp%-2u %s %c%c%c%c ", i, mode[a], (cfg & PMP_R) ? 'R' : '-',
	       (cfg & PMP_W) ? 'W' : '-', (cfg & PMP_X) ? 'X' : '-', (cfg & PMP_L) ? 'L' : '-');
	if (a == PMP_A_OFF) {
		printk("%-23s ", "");
	} else if (all) {
		printk("%-23s ", "whole address space");
	} else {
		printk("0x%08lx-0x%08lx ", (unsigned long)start, (unsigned long)(end - 1));
	}
	printk("%s\n", what);
}

void pmp_dump_user(const struct k_thread *thread)
{
	const uint8_t *cfg = (const uint8_t *)thread->arch.u_mode_pmpcfg_regs;
	unsigned int stack_slot = thread->arch.u_mode_pmp_domain_offset - 1;
	unsigned int end = thread->arch.u_mode_pmp_end_index;
	unsigned long addr[CONFIG_PMP_SLOTS];

	printk("PMP, U-mode view of %s (%d slots):\n", k_thread_name_get((k_tid_t)thread),
	       CONFIG_PMP_SLOTS);

	for (unsigned int i = 0; i < CONFIG_PMP_SLOTS; i++) {
		unsigned long prev = (i == 0) ? 0 : addr[i - 1];
		uint8_t c = cfg[i];
		const char *what;

		if (i < stack_slot) {
			addr[i] = read_pmpaddr(i); /* locked, the same in every mode */
			what = "global";
		} else if (i == stack_slot) {
			addr[i] = thread->arch.u_mode_pmpaddr_regs[i];
			what = "thread stack";
		} else if (i < end) {
			addr[i] = thread->arch.u_mode_pmpaddr_regs[i];
			what = "memory domain partition";
#ifdef CONFIG_PMP_DATA_EXECUTION_PREVENTION
		} else if (i == CONFIG_PMP_SLOTS - 2) {
			/* written straight to the CSRs on each switch to U-mode */
			addr[i] = ~0UL;
			c = (PMP_A_NAPOT << 3);
			what = "user-mode blocker (only while in U-mode)";
		} else if (i == CONFIG_PMP_SLOTS - 1) {
			addr[i] = read_pmpaddr(i);
			what = "no execute anywhere else (locked)";
#endif
		} else {
			addr[i] = 0;
			c = 0;
			what = "unused";
		}
		print_slot(i, c, addr[i], prev, what);
	}
}
