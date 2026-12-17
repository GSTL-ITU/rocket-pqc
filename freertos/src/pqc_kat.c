/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * The PQC harnesses under FreeRTOS: the same logic and output as the Zephyr
 * app's app/src/pqc_kat.c (kept apart so the Zephyr baseline stays
 * untouched), with the console instead of printk. Every digest line the
 * harnesses print is compared with the native build (app/pqc/pqc_expected.h,
 * make pqc-native); "PQC KAT: PASS" when all harnesses return 0 and printed
 * exactly the native digests.
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "console.h"
#include "pqc_kat.h"

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

struct pqc_digest {
	const char *scheme;
	const char *name;
	int run;
	const char *hex;
};

#include "pqc_expected.h"

int pqc_mlkem768_main(void);
int pqc_mldsa44_main(void);

static const char *current;
static bool seen[ARRAY_SIZE(pqc_expected)];
static int mismatches;

static void check_digest(char *args)
{
	/* "<name> <run> <hex>\n" */
	char *name = args;
	char *run = strchr(name, ' ');
	char *hex = run ? strchr(run + 1, ' ') : NULL;

	if (hex == NULL) {
		cprintf("pqc: unreadable digest line\n");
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
				cprintf("pqc: %s %s differs from the native build (%s)\n", current,
					name, e->hex);
				mismatches++;
			}
			seen[i] = true;
			return;
		}
	}
	cprintf("pqc: %s %s run %s is not in the native build\n", current, name, run);
	mismatches++;
}

int pqc_printf(const char *fmt, ...)
{
	char line[160];
	va_list ap;

	va_start(ap, fmt);
	int n = vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);

	cprintf("%s", line);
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
		cprintf("pqc: %s harness reports %d failed checks\n", scheme, ret);
	}
	return ret != 0;
}

int pqc_kat(void)
{
	int fails = run_harness("mlkem768", pqc_mlkem768_main);

#if FRTOS_PQC_MLDSA
	fails += run_harness("mldsa44", pqc_mldsa44_main);
#endif

	int missing = 0;

	for (size_t i = 0; i < ARRAY_SIZE(pqc_expected); i++) {
		bool ran = strcmp(pqc_expected[i].scheme, "mlkem768") == 0 || FRTOS_PQC_MLDSA;

		if (ran && !seen[i]) {
			cprintf("pqc: %s %s not printed\n", pqc_expected[i].scheme,
				pqc_expected[i].name);
			missing++;
		}
	}

	if (fails || mismatches || missing) {
		cprintf("PQC KAT: FAIL (%d harnesses, %d digests differ, %d missing)\n", fails,
			mismatches, missing);
		return -1;
	}
	cprintf("PQC KAT: PASS (%s)\n",
		FRTOS_PQC_MLDSA ? "ML-KEM-768, ML-DSA-44" : "ML-KEM-768 only");
	return 0;
}
