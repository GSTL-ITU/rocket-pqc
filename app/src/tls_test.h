/* SPDX-License-Identifier: Apache-2.0 */
#ifndef TLS_TEST_H
#define TLS_TEST_H

#include <stdbool.h>
#include <zephyr/kernel.h>

/* TLS 1.3 handshake in its own user-mode domain; "TLS TEST: PASS" or FAIL, 0 on PASS */
int tls_test(void);
/* from the fatal error handler (src/isolation.c): true if the fault was the TLS test's */
bool tls_fault_hook(struct k_thread *thread, unsigned int reason);

#endif
