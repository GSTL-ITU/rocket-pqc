/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Console and end of run, per board (include/board.h).
 *
 * QEMU virt: NS16550 transmit register, SiFive test device to exit.
 *
 * Nexys Video over UART-TSI: HTIF, as in the Zephyr SoC
 * (soc/gstl/tinyrocket_pqc/htif.c, see the notes there). Each line goes to
 * uart_tsi (fesvr) as a write(1, ...) system call through a magic memory
 * block; tohost = (code << 1) | 1 ends the run. Only the low word of the
 * 64-bit tohost is written (one store), so fesvr never sees half a command.
 *
 * Nexys Video, preloaded (nexys_video): SiFive UART (txdata bit 31 = FIFO
 * full); the divisor is set on first use, as Zephyr's driver does from
 * current-speed. No exit: the end line, then wait.
 *
 * Every board prints "rocket-pqc: run end, exit <code>" last, as the Zephyr
 * app does, so the host knows when a run is over.
 *
 * Characters go out with interrupts off, as Zephyr's printk hook does
 * (irq_lock): the tick interrupt cannot split a line.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "board.h"
#include "console.h"

int cvprintf(const char *fmt, va_list ap)
{
	char buf[160];
	int n = vsnprintf(buf, sizeof(buf), fmt, ap);

	for (const char *p = buf; *p; p++) {
		board_putc(*p);
	}
	return n;
}

int cprintf(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	int n = cvprintf(fmt, ap);
	va_end(ap);
	return n;
}

static inline unsigned long irq_lock(void)
{
	unsigned long m;

	__asm__ volatile("csrrci %0, mstatus, 8" : "=r"(m));
	return m & 8;
}

static inline void irq_unlock(unsigned long key)
{
	__asm__ volatile("csrs mstatus, %0" ::"r"(key));
}

static void end_line(int code)
{
	cprintf("rocket-pqc: run end, exit %d\n", code);
}

#if defined(BOARD_NS16550_BASE)

#define THR 0
#define LSR 5
#define LSR_THRE 0x20

void board_putc(char c)
{
	volatile uint8_t *u = (volatile uint8_t *)BOARD_NS16550_BASE;
	unsigned long key = irq_lock();

	while (!(u[LSR] & LSR_THRE)) {
	}
	u[THR] = (uint8_t)c;
	irq_unlock(key);
}

void board_exit(int code)
{
	volatile uint32_t *test = (volatile uint32_t *)BOARD_SIFIVE_TEST;

	end_line(code);
	irq_lock();
	*test = code == 0 ? 0x5555 : (((uint32_t)code << 16) | 0x3333);
	for (;;) {
	}
}

#elif defined(BOARD_HTIF)

volatile uint64_t tohost __attribute__((section(".htif"), aligned(8)));
volatile uint64_t fromhost __attribute__((section(".htif"), aligned(8)));

#define SYS_WRITE 64
#define LINE_MAX  128

static volatile uint64_t magic_mem[8] __attribute__((aligned(64)));
static char line[LINE_MAX];
static size_t line_len;

static void htif_send(uint32_t value)
{
	*(volatile uint32_t *)&tohost = value;
}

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

void board_putc(char c)
{
	unsigned long key = irq_lock();

	line[line_len++] = c;
	if (c == '\n' || line_len == LINE_MAX) {
		htif_flush();
	}
	irq_unlock(key);
}

void board_exit(int code)
{
	end_line(code);
	irq_lock();
	htif_flush();
	fromhost = 0;
	htif_send(((uint32_t)(code != 0) << 1) | 1);
	for (;;) {
	}
}

#elif defined(BOARD_SIFIVE_UART)

#define UART_TXDATA 0x00
#define UART_TXCTRL 0x08
#define UART_DIV    0x18

static inline volatile uint32_t *uart_reg(unsigned int off)
{
	return (volatile uint32_t *)(BOARD_SIFIVE_UART + off);
}

void board_putc(char c)
{
	static int ready;
	unsigned long key = irq_lock();

	if (!ready) {
		*uart_reg(UART_DIV) = BOARD_CPU_HZ / BOARD_UART_BAUD - 1;
		*uart_reg(UART_TXCTRL) = 1; /* txen, one stop bit */
		ready = 1;
	}
	while (*uart_reg(UART_TXDATA) & 0x80000000u) {
	}
	*uart_reg(UART_TXDATA) = (uint8_t)c;
	irq_unlock(key);
}

void board_exit(int code)
{
	end_line(code);
	irq_lock();
	for (;;) {
		__asm__ volatile("wfi");
	}
}

#endif
