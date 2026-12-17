/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * M4: the PQC harnesses of lib/common-pqc-lib-riscv under Zephyr. Each
 * harness (ML-KEM-768, ML-DSA-44) times its operations with mcycle and
 * prints a digest of every output; its main() is linked in as
 * pqc_<scheme>_main (app/CMakeLists.txt). pqc_printf, the harnesses' printf
 * (app/pqc/bench_zephyr.h), compares each digest line with the native build
 * of the same harness (pqc_expected.h, make pqc-native).
 *
 * Verdict: "PQC KAT: PASS" when every harness returns 0 (its own checks:
 * shared secrets match, signatures verify, bad inputs are rejected) and
 * printed exactly the native digests.
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "pqc_kat.h"

struct pqc_digest {
	const char *scheme;
	const char *name;
	int run;
	const char *hex;
};

#include "pqc_expected.h"

int pqc_mlkem768_main(void);
int pqc_mldsa44_main(void);

/* in the PQC user thread's domain when it runs there (src/pqc_user.c) */
#ifdef CONFIG_APP_PQC_USER
#include <zephyr/app_memory/app_memdomain.h>
#define PQC_BSS K_APP_BMEM(pqc_part)
#else
#define PQC_BSS
#endif

PQC_BSS static const char *current;       /* scheme whose harness is running */
PQC_BSS static bool seen[ARRAY_SIZE(pqc_expected)];
PQC_BSS static int mismatches;

static void check_digest(char *args)
{
	/* "<name> <run> <hex>\n" */
	char *name = args;
	char *run = strchr(name, ' ');
	char *hex = run ? strchr(run + 1, ' ') : NULL;

	if (hex == NULL) {
		printk("pqc: unreadable digest line\n");
		mismatches++;
		return;
	}
	*run++ = '\0';
	*hex++ = '\0';
	hex[strcspn(hex, "\r\n")] = '\0';

	for (size_t i = 0; i < ARRAY_SIZE(pqc_expected); i++) {
		const struct pqc_digest *e = &pqc_expected[i];

		if (strcmp(e->scheme, current) == 0 && strcmp(e->name, name) == 0 &&
		    e->run == atoi(run)) {
			if (strcmp(e->hex, hex) != 0) {
				printk("pqc: %s %s differs from the native build (%s)\n",
				       current, name, e->hex);
				mismatches++;
			}
			seen[i] = true;
			return;
		}
	}
	printk("pqc: %s %s run %s is not in the native build\n", current, name, run);
	mismatches++;
}

int pqc_printf(const char *fmt, ...)
{
	char line[160];
	va_list ap;

	va_start(ap, fmt);
	int n = vsnprintk(line, sizeof(line), fmt, ap);
	va_end(ap);

	printk("%s", line);
	if (strncmp(line, "digest ", 7) == 0) {
		check_digest(line + 7);
	}
	return n;
}

static int run_harness(const char *scheme, int (*harness)(void))
{
	current = scheme;
	int ret = harness();

	if (ret != 0) {
		printk("pqc: %s harness reports %d failed checks\n", scheme, ret);
	}
	return ret != 0;
}

int pqc_kat(void)
{
	int fails = run_harness("mlkem768", pqc_mlkem768_main);

	if (IS_ENABLED(CONFIG_APP_PQC_MLDSA)) {
		fails += run_harness("mldsa44", pqc_mldsa44_main);
	}

	int missing = 0;

	for (size_t i = 0; i < ARRAY_SIZE(pqc_expected); i++) {
		bool ran = strcmp(pqc_expected[i].scheme, "mlkem768") == 0 ||
			   IS_ENABLED(CONFIG_APP_PQC_MLDSA);

		if (ran && !seen[i]) {
			printk("pqc: %s %s not printed\n", pqc_expected[i].scheme,
			       pqc_expected[i].name);
			missing++;
		}
	}

	if (fails || mismatches || missing) {
		printk("PQC KAT: FAIL (%d harnesses, %d digests differ, %d missing)\n", fails,
		       mismatches, missing);
		return -1;
	}
	printk("PQC KAT: PASS (%s)\n",
	       IS_ENABLED(CONFIG_APP_PQC_MLDSA) ? "ML-KEM-768, ML-DSA-44" : "ML-KEM-768 only");
	return 0;
}
