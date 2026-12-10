/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Boot message and the ISA the core reports in misa (M0), then the
 * user-mode isolation test (M1). The misa line on QEMU and on the Rocket core
 * shows whether U-mode is there: Rocket's devicetree "riscv,isa" string has
 * no U, misa does (bit 20).
 */

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/arch/riscv/csr.h>

#include "isolation.h"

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

	return isolation_test();
}
