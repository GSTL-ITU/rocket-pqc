/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Boot message and the ISA the core reports in misa (M0), then the
 * user-mode isolation test (M1), then the PQC known-answer tests (M4,
 * CONFIG_APP_PQC_KAT). The misa line on QEMU and on the Rocket core
 * shows whether U-mode is there: Rocket's devicetree "riscv,isa" string has
 * no U, misa does (bit 20).
 *
 * Where the board can power off (CONFIG_POWEROFF; on tinyrocket_pqc this ends
 * the RTL simulation), main() does so after the tests instead of returning.
 */

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/poweroff.h>
#include <zephyr/arch/riscv/csr.h>

#include "isolation.h"
#include "pqc_kat.h"

/*
 * How much of main()'s stack the harnesses used. The stack is larger than
 * CONFIG_MAIN_STACK_SIZE when the PMP needs power-of-two regions.
 */
static void print_main_stack_use(void)
{
	size_t size = k_current_get()->stack_info.size;
	size_t unused;

	if (k_thread_stack_space_get(k_current_get(), &unused) == 0) {
		printk("rocket-pqc: main stack %u of %u bytes used\n",
		       (unsigned int)(size - unused), (unsigned int)size);
	}
}

int main(void)
{
	/* main() runs in a kernel thread, i.e. in M-mode, so misa is readable */
	unsigned long misa = csr_read(misa);
	char ext[27];
	int n = 0;

	for (int i = 0; i < 26; i++) {
		if (misa & (1UL << i)) {
			ext[n++] = (char)('a' + i);
		}
	}
	ext[n] = '\0';

	printk("rocket-pqc: hello from %s\n", CONFIG_BOARD);
	printk("rocket-pqc: misa 0x%08lx (rv%d%s), U-mode %s\n", misa,
	       (int)(8 * sizeof(long)), ext, (misa & (1UL << ('u' - 'a'))) ? "yes" : "no");

	int ret = 0;

#ifdef CONFIG_APP_ISOLATION_TEST
	ret = isolation_test();
#endif

	if (IS_ENABLED(CONFIG_APP_PQC_KAT)) {
		ret |= pqc_kat();
		print_main_stack_use();
	}

	if (IS_ENABLED(CONFIG_POWEROFF)) {
		sys_poweroff();
	}
	return ret;
}
