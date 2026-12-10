/* SPDX-License-Identifier: Apache-2.0 */

#ifndef ROCKET_PQC_PMP_DUMP_H
#define ROCKET_PQC_PMP_DUMP_H

#include <zephyr/kernel.h>

/*
 * Print the PMP slots as a user thread sees them: the global (locked) slots,
 * the thread's stack and memory-domain slots, and the two slots Zephyr keeps
 * for data execution prevention. Call from M-mode (e.g. the fatal error
 * handler), after the thread has run in user mode at least once.
 */
void pmp_dump_user(const struct k_thread *thread);

#endif /* ROCKET_PQC_PMP_DUMP_H */
