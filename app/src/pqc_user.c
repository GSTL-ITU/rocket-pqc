/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * M4b: the PQC harnesses in a user thread in their own memory domain.
 *
 * The domain (pqc_domain) holds:
 *   - pqc_part: the PQC libraries' globals (app/CMakeLists.txt puts them
 *     there), i.e. their keys and state, and the digest check's state
 *     (src/pqc_kat.c);
 *   - z_libc_partition: picolibc's globals (vsnprintk, string functions).
 * The thread's stack is its own (PMP region of the thread). Code and rodata
 * are readable by every user thread (Zephyr's global ROM region): the
 * isolation is of data, i.e. keys and intermediate values. Any other user
 * thread faults on them, as the spy of the isolation test does on its key.
 *
 * main() (M-mode) starts the thread and waits for it; the verdict is written
 * into pqc_part, which main() can read (M-mode is not restricted).
 */

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/libc-hooks.h>
#include <zephyr/app_memory/app_memdomain.h>

#include "pqc_kat.h"

/* ML-DSA-44 signing peaks at ~53 KB; a power of two (NAPOT PMP region) */
#define PQC_STACK_SIZE 65536

K_APPMEM_PARTITION_DEFINE(pqc_part);
K_APP_BMEM(pqc_part) static int pqc_result;

static struct k_mem_domain pqc_domain;
/* a user stack (K_THREAD_STACK_DEFINE) in its own section: app/pqc-stack.ld */
Z_THREAD_STACK_DEFINE_IN(pqc_stack, PQC_STACK_SIZE, Z_GENERIC_SECTION(.pqc_stack));
static struct k_thread pqc_thread;

static void pqc_entry(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	pqc_result = pqc_kat();
}

int pqc_kat_user(void)
{
	struct k_mem_partition *parts[] = {
		&pqc_part,
#ifdef Z_LIBC_PARTITION_EXISTS
		&z_libc_partition,
#endif
	};
	size_t unused;
	int rc;

	rc = k_mem_domain_init(&pqc_domain, ARRAY_SIZE(parts), parts);
	if (rc != 0) {
		printk("PQC KAT: FAIL (k_mem_domain_init: %d)\n", rc);
		return rc;
	}

	k_tid_t tid = k_thread_create(&pqc_thread, pqc_stack, K_THREAD_STACK_SIZEOF(pqc_stack),
				      pqc_entry, NULL, NULL, NULL, K_PRIO_PREEMPT(1), K_USER,
				      K_FOREVER);

	k_thread_name_set(tid, "pqc_thread");
	rc = k_mem_domain_add_thread(&pqc_domain, tid);
	if (rc != 0) {
		printk("PQC KAT: FAIL (k_mem_domain_add_thread: %d)\n", rc);
		return rc;
	}
	printk("pqc: user thread, domain: pqc_part 0x%08lx+0x%zx, stack %u bytes\n",
	       (unsigned long)pqc_part.start, pqc_part.size,
	       (unsigned int)K_THREAD_STACK_SIZEOF(pqc_stack));
	pqc_result = -1; /* stays so if the thread dies */
	k_thread_start(tid);
	k_thread_join(tid, K_FOREVER);

	if (k_thread_stack_space_get(tid, &unused) == 0) {
		printk("rocket-pqc: pqc thread stack %u of %u bytes used\n",
		       (unsigned int)(pqc_thread.stack_info.size - unused),
		       (unsigned int)pqc_thread.stack_info.size);
	}
	return pqc_result;
}
