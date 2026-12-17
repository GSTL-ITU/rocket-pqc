/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Platform of the PQC harnesses' bench.h under Zephyr (BENCH_PLATFORM, see
 * lib/common-pqc-lib-riscv/hornet/bench.h): the core's mcycle and minstret,
 * and printf replaced by pqc_printf (app/src/pqc_kat.c), which prints through
 * printk and checks every digest line against the native build.
 *
 * The harnesses run in main(), a kernel thread (M-mode), or in their own
 * user thread (CONFIG_APP_PQC_USER, src/pqc_user.c).
 */

#ifndef BENCH_ZEPHYR_H
#define BENCH_ZEPHYR_H

#include <stdint.h>
#include <zephyr/devicetree.h>
#include <zephyr/arch/riscv/csr.h>

/* RV32: read the 64-bit counter as high, low, high again (carry in between) */
#define BENCH_CSR64(lo, hi) ({                                   \
		uint32_t h_, l_;                                 \
		do {                                             \
			h_ = csr_read(hi);                       \
			l_ = csr_read(lo);                       \
		} while (h_ != csr_read(hi));                    \
		((uint64_t)h_ << 32) | l_;                       \
	})

/*
 * In a user thread (CONFIG_APP_PQC_USER) the machine counters are not
 * readable; their user-mode views cycle and instret are (the same counters,
 * mcounteren set by main()).
 */
#ifdef CONFIG_APP_PQC_USER
static inline uint64_t bench_cycles(void)
{
	return BENCH_CSR64(cycle, cycleh);
}

static inline uint64_t bench_instret(void)
{
	return BENCH_CSR64(instret, instreth);
}
#else
static inline uint64_t bench_cycles(void)
{
	return BENCH_CSR64(mcycle, mcycleh);
}

static inline uint64_t bench_instret(void)
{
	return BENCH_CSR64(minstret, minstreth);
}
#endif

/* the core clock from the board's devicetree (cpu@0 clock-frequency), 0 if unknown */
static inline uint32_t bench_clk_hz(void)
{
	return DT_PROP_OR(DT_PATH(cpus, cpu_0), clock_frequency, 0);
}

int pqc_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define printf pqc_printf

#endif
