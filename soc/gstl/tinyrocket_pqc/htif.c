/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * HTIF: talking to the host's front-end server (fesvr: the simulator's
 * harness, or uart_tsi on the FPGA when programs are loaded over UART-TSI).
 * fesvr polls the ELF symbol tohost over TSI and answers in fromhost (it
 * ignores tohost unless both exist, riscv-isa-sim fesvr/htif.cc).
 *
 * - sys_poweroff() (CONFIG_POWEROFF): tohost = (code << 1) | 1 makes fesvr
 *   exit with code 0: the simulation or uart_tsi ends.
 * - console (CONFIG_TINYROCKET_PQC_HTIF_CONSOLE): printk output goes to the
 *   host's stdout through fesvr's syscall proxy (device 0): tohost = address of
 *   a "magic memory" block { SYS_write, fd, buf, len }; fesvr does the write
 *   and sets fromhost. On RV32 the 64-bit tohost is written with two stores;
 *   fesvr may read it in between, so only the low word is ever written (the
 *   block's address, or 1): one store, the high word stays 0. Lines are
 *   buffered, one round trip per line.
 */

#include <stdint.h>
#include <zephyr/devicetree.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/poweroff.h>
#include <zephyr/sys/printk-hooks.h>

volatile uint64_t tohost __aligned(8);
volatile uint64_t fromhost __aligned(8);

static void htif_send(uint32_t value)
{
	*(volatile uint32_t *)&tohost = value; /* low word, see above */
}

#ifdef CONFIG_TINYROCKET_PQC_HTIF_CONSOLE

#define SYS_WRITE 64
#define LINE_MAX  128

static volatile uint64_t magic_mem[8] __aligned(64);
static char line[LINE_MAX];
static size_t line_len;

static void htif_flush(void)
{
	if (line_len == 0) {
		return;
	}
	magic_mem[0] = SYS_WRITE;
	magic_mem[1] = 1; /* stdout */
	magic_mem[2] = (uintptr_t)line;
	magic_mem[3] = line_len;
	htif_send((uint32_t)(uintptr_t)magic_mem);
	while (fromhost == 0) {
	}
	fromhost = 0;
	line_len = 0;
}

static int htif_console_out(int c)
{
	unsigned int key = irq_lock();

	line[line_len++] = (char)c;
	if (c == '\n' || line_len == LINE_MAX) {
		htif_flush();
	}
	irq_unlock(key);
	return c;
}

static int htif_console_init(void)
{
	__printk_hook_install(htif_console_out);
	return 0;
}

/* first thing in PRE_KERNEL_1: the boot banner and early messages go out too */
SYS_INIT(htif_console_init, PRE_KERNEL_1, 0);

#endif /* CONFIG_TINYROCKET_PQC_HTIF_CONSOLE */

#ifdef CONFIG_POWEROFF

#if DT_HAS_CHOSEN(zephyr_console)
/* Time for the UART TX FIFO (8 entries) and its shift register to empty;
 * at most 11 bits per character (start, 8 data, 2 stop). */
#define CONSOLE_BAUD DT_PROP(DT_CHOSEN(zephyr_console), current_speed)
#define TX_DRAIN_US  ((8 + 1) * 11 * USEC_PER_SEC / CONSOLE_BAUD + 1)
#else
#define TX_DRAIN_US 0
#endif

void z_sys_poweroff(void)
{
#ifdef CONFIG_TINYROCKET_PQC_HTIF_CONSOLE
	htif_flush();
#endif
	k_busy_wait(TX_DRAIN_US);
	fromhost = 0;
	htif_send(1); /* exit code 0 */
	for (;;) {
	}
}

#endif /* CONFIG_POWEROFF */
