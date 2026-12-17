/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Platform of the PQC harnesses' bench.h under FreeRTOS (BENCH_PLATFORM, see
 * lib/common-pqc-lib-riscv/hornet/bench.h), the counterpart of
 * app/pqc/bench_zephyr.h: mcycle/minstret (tasks run in M-mode) and printf
 * replaced by pqc_printf (src/pqc_kat.c), which checks every digest line.
 */

#ifndef BENCH_FREERTOS_H
#define BENCH_FREERTOS_H

#include <stdint.h>
#include "board.h"

/* RV32: read the 64-bit counter as high, low, high again (carry in between) */
#define BENCH_CSR64(lo, hi) ({                                          \
		uint32_t h_, l_, h2_;                                   \
		do {                                                    \
			__asm__ volatile("csrr %0, " #hi : "=r"(h_));   \
			__asm__ volatile("csrr %0, " #lo : "=r"(l_));   \
			__asm__ volatile("csrr %0, " #hi : "=r"(h2_));  \
		} while (h_ != h2_);                                    \
		((uint64_t)h_ << 32) | l_;                              \
	})

static inline uint64_t bench_cycles(void)
{
	return BENCH_CSR64(mcycle, mcycleh);
}

static inline uint64_t bench_instret(void)
{
	return BENCH_CSR64(minstret, minstreth);
}

static inline uint32_t bench_clk_hz(void)
{
	return BOARD_CPU_HZ;
}

int pqc_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define printf pqc_printf

#endif
