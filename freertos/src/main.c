/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * FreeRTOS counterpart of app/src/main.c: boot message and misa, then the
 * PQC known-answer tests (the same harnesses, the same digest check) in one
 * task with a 64 KiB stack, as Zephyr's main thread has
 * (CONFIG_MAIN_STACK_SIZE). There is no isolation test: FreeRTOS's RISC-V
 * port runs every task in M-mode.
 *
 * Output lines are those of the Zephyr app where they mean the same, so the
 * dashboard's log parser reads both.
 */

#include <stdint.h>
#include "FreeRTOS.h"
#include "task.h"

#include "board.h"
#include "console.h"
#include "pqc_kat.h"

/* FRTOS_PQC_STACK_KIB in CMakeLists.txt; no power of two needed (no PMP) */
#define PQC_STACK_BYTES (FRTOS_PQC_STACK_BYTES)
#define PQC_STACK_WORDS (PQC_STACK_BYTES / sizeof(StackType_t))

static StaticTask_t pqc_tcb;
static StackType_t pqc_stack[PQC_STACK_WORDS] __attribute__((aligned(16)));

static void pqc_task(void *arg)
{
	(void)arg;
	int ret = pqc_kat();
	size_t unused = uxTaskGetStackHighWaterMark(NULL) * sizeof(StackType_t);

	cprintf("rocket-pqc: pqc task stack %u of %u bytes used\n",
		(unsigned int)(PQC_STACK_BYTES - unused), (unsigned int)PQC_STACK_BYTES);
	board_exit(ret != 0);
}

int main(void)
{
	unsigned long misa;
	char ext[27];
	int n = 0;

	__asm__ volatile("csrr %0, misa" : "=r"(misa));
	for (int i = 0; i < 26; i++) {
		if (misa & (1UL << i)) {
			ext[n++] = (char)('a' + i);
		}
	}
	ext[n] = '\0';

	cprintf("*** Booting FreeRTOS %s ***\n", tskKERNEL_VERSION_NUMBER);
	cprintf("rocket-pqc: hello from %s\n", BOARD_NAME);
	cprintf("rocket-pqc: misa 0x%08lx (rv%d%s), U-mode %s\n", misa, (int)(8 * sizeof(long)),
		ext, (misa & (1UL << ('u' - 'a'))) ? "yes" : "no");

	if (xTaskCreateStatic(pqc_task, "pqc", PQC_STACK_WORDS, NULL, tskIDLE_PRIORITY + 1,
			      pqc_stack, &pqc_tcb) == NULL) {
		cprintf("rocket-pqc: cannot create the pqc task\n");
		return 1;
	}
	vTaskStartScheduler(); /* does not return */
	return 1;
}

/* ---- hooks the configuration asks for --------------------------------------- */

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
	(void)task;
	cprintf("FATAL: stack overflow in task %s\n", name);
	board_exit(2);
}

void vAssertCalled(const char *file, int line)
{
	cprintf("FATAL: assert %s:%d\n", file, line);
	board_exit(3);
}

/* exceptions (portASM.S calls this for every synchronous trap but ecall) */
void freertos_risc_v_application_exception_handler(void)
{
	unsigned long mcause, mepc, mtval;

	__asm__ volatile("csrr %0, mcause" : "=r"(mcause));
	__asm__ volatile("csrr %0, mepc" : "=r"(mepc));
	__asm__ volatile("csrr %0, mtval" : "=r"(mtval));
	cprintf("FATAL: exception mcause %lu mepc 0x%08lx mtval 0x%08lx\n", mcause, mepc, mtval);
	board_exit(4);
}
