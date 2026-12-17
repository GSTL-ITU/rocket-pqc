/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * FreeRTOS kernel configuration for the rocket-pqc comparison. Chosen to
 * match the Zephyr builds where the two kernels have the same knob:
 *
 * - 1 kHz tick (CONFIG_SYS_CLOCK_TICKS_PER_SEC=1000 on the Nexys Video boards).
 * - No kernel asserts (Zephyr's CONFIG_ASSERT is off); -DFRTOS_ASSERT=ON for
 *   debugging.
 * - Static allocation only, no heap: every byte of RAM shows up in the ELF's
 *   sections, so footprints compare with `size`.
 * - Everything runs in M-mode: the upstream RISC-V port has no PMP/U-mode
 *   support, so there is no isolation (the Zephyr build has it).
 */

#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include "board.h"

/* ---- RISC-V port (portable/GCC/RISC-V) ---------------------------------- */
#define configMTIME_BASE_ADDRESS    BOARD_CLINT_MTIME
#define configMTIMECMP_BASE_ADDRESS BOARD_CLINT_MTIMECMP
/* The port programs mtimecmp with configCPU_CLOCK_HZ / configTICK_RATE_HZ
 * (port.c, uxTimerIncrementsForOneTick): it is the mtime rate, not the
 * core clock (50 kHz vs 50 MHz on the Nexys Video). */
#define configCPU_CLOCK_HZ          BOARD_MTIME_HZ
/* the trap handler's own stack (port.c: xISRStack) */
#define configISR_STACK_SIZE_WORDS  512

/* ---- scheduler -------------------------------------------------------------*/
#define configTICK_RATE_HZ          1000
#define configUSE_PREEMPTION        1
#ifndef FRTOS_TIME_SLICING
#define FRTOS_TIME_SLICING 1
#endif
#define configUSE_TIME_SLICING      FRTOS_TIME_SLICING
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0
#define configUSE_TICKLESS_IDLE     0
#define configMAX_PRIORITIES        5
#define configMINIMAL_STACK_SIZE    256     /* words: the idle task */
#define configMAX_TASK_NAME_LEN     12
#define configTICK_TYPE_WIDTH_IN_BITS TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD     1
#define configNUMBER_OF_CORES       1

/* ---- memory ------------------------------------------------------------- */
#define configSUPPORT_STATIC_ALLOCATION  1
#define configSUPPORT_DYNAMIC_ALLOCATION 0
#define configKERNEL_PROVIDED_STATIC_MEMORY 1  /* idle task's TCB and stack */
#define configCHECK_FOR_STACK_OVERFLOW   2     /* also fills stacks: high-water marks */

/* ---- features: what the benchmarks use, nothing else ---------------------- */
#define configUSE_TASK_NOTIFICATIONS 1
#define configUSE_MUTEXES            0
#define configUSE_RECURSIVE_MUTEXES  0
#define configUSE_COUNTING_SEMAPHORES 1
#define configUSE_QUEUE_SETS         0
#define configUSE_TIMERS             0
#define configUSE_CO_ROUTINES        0
#define configUSE_IDLE_HOOK          0
#define configUSE_TICK_HOOK          0
#define configUSE_MALLOC_FAILED_HOOK 0
#define configUSE_TRACE_FACILITY     0
#define configUSE_STATS_FORMATTING_FUNCTIONS 0
#define configGENERATE_RUN_TIME_STATS 0
#define configQUEUE_REGISTRY_SIZE    0
#define configENABLE_BACKWARD_COMPATIBILITY 0
#define configUSE_NEWLIB_REENTRANT   0

#define INCLUDE_vTaskDelay                  1
#define INCLUDE_vTaskDelayUntil             1
#define INCLUDE_vTaskSuspend                1
#define INCLUDE_uxTaskGetStackHighWaterMark 1
#define INCLUDE_xTaskGetCurrentTaskHandle   1

#if defined(FRTOS_ASSERT) && FRTOS_ASSERT
void vAssertCalled(const char *file, int line);
#define configASSERT(x) do { if (!(x)) vAssertCalled(__FILE__, __LINE__); } while (0)
#endif

#endif
