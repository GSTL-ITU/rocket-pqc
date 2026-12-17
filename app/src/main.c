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
#include "tls_test.h"

/*
 * How much of main()'s stack the harnesses used. The stack is larger than
 * CONFIG_MAIN_STACK_SIZE when the PMP needs power-of-two regions.
 */
#if defined(CONFIG_APP_PQC_KAT) && !defined(CONFIG_APP_PQC_USER)
static void print_main_stack_use(void)
{
	size_t size = k_current_get()->stack_info.size;
	size_t unused;

	if (k_thread_stack_space_get(k_current_get(), &unused) == 0) {
		printk("rocket-pqc: main stack %u of %u bytes used\n",
		       (unsigned int)(size - unused), (unsigned int)size);
	}
}
#endif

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

#if defined(CONFIG_USERSPACE)
	/*
	 * User threads (PQC, TLS) read the cycle and instret counters.
	 * Zephyr 4.5 sets mcounteren only on secondary harts
	 * (z_riscv_counteren_init() is called from smp.c), so main() does it,
	 * with scounteren on a core that has S-mode (QEMU; the Rocket core
	 * here has none).
	 */
	csr_write(mcounteren, 0x5);
	if (misa & (1UL << ('s' - 'a'))) {
		csr_write(scounteren, 0x5);
	}
#endif

#if defined(CONFIG_APP_PQC_USER)
	ret |= pqc_kat_user();
#elif defined(CONFIG_APP_PQC_KAT)
	ret |= pqc_kat();
	print_main_stack_use();
#endif

#ifdef CONFIG_APP_TLS
	ret |= tls_test();
#endif

	/* the host's board check (Makefile) stops reading at this line */
	printk("rocket-pqc: run end, exit %d\n", ret != 0);

	if (IS_ENABLED(CONFIG_POWEROFF)) {
		sys_poweroff();
	}
	return ret;
}
