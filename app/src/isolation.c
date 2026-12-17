/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * M1: user-mode isolation with Zephyr memory domains, enforced by the PMP.
 *
 * A memory partition (k_mem_partition) is a block of RAM with access rights;
 * a memory domain (k_mem_domain) is the set of partitions that the user
 * threads in it may access. On RISC-V, Zephyr programs each partition of the
 * running user thread's domain into a PMP slot; any other address faults in
 * U-mode.
 *
 *   key_part     the key (and its digest); in key_domain only
 *   spy_part     spy_thread's own data; in spy_domain only
 *   key_thread   user mode, key_domain: reads the key, stores its digest
 *   spy_thread   user mode, spy_domain: reads the key, must get a load access
 *                fault (mcause 5) with mtval = the key's address
 *
 * The fatal error handler below records the fault; when it returns, Zephyr
 * aborts only the faulting thread and the test goes on in main().
 */

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/kernel.h>
#include <zephyr/fatal.h>
#include <zephyr/sys/printk.h>
#include <zephyr/app_memory/app_memdomain.h>
#include <zephyr/arch/riscv/csr.h>

#include "isolation.h"
#include "pmp_dump.h"
#include "tls_test.h"

#define KEY_LEN                  32
#define STACK_SIZE               1024
#define THREAD_PRIO              K_PRIO_PREEMPT(1)
#define MCAUSE_LOAD_ACCESS_FAULT 5

K_APPMEM_PARTITION_DEFINE(key_part);
/* a test pattern, not a real key */
K_APP_DMEM(key_part) uint8_t secret_key[KEY_LEN] = {
	0x52, 0x4f, 0x43, 0x4b, 0x45, 0x54, 0x2d, 0x50, 0x51, 0x43, 0x2d, 0x54, 0x45, 0x53, 0x54, 0x2d,
	0x4b, 0x45, 0x59, 0x2d, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x41, 0x42,
};
K_APP_BMEM(key_part) uint32_t key_digest;

K_APPMEM_PARTITION_DEFINE(spy_part);
K_APP_BMEM(spy_part) volatile uint32_t spy_loot;
K_APP_BMEM(spy_part) volatile bool spy_read_key;

static struct k_mem_domain key_domain;
static struct k_mem_domain spy_domain;

K_THREAD_STACK_DEFINE(key_stack, STACK_SIZE);
K_THREAD_STACK_DEFINE(spy_stack, STACK_SIZE);
static struct k_thread key_thread;
static struct k_thread spy_thread;

/* written by the fatal error handler (M-mode), read by isolation_test() */
static volatile bool spy_faulted;
static volatile bool unexpected_fault;
static volatile unsigned long fault_mcause;
static volatile unsigned long fault_mtval;

/* 32-bit FNV-1a */
static uint32_t digest(const uint8_t *p, size_t n)
{
	uint32_t h = 0x811c9dc5u;

	for (size_t i = 0; i < n; i++) {
		h = (h ^ p[i]) * 0x01000193u;
	}
	return h;
}

static void key_entry(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	key_digest = digest(secret_key, KEY_LEN);
	printk("key_thread (user, key domain): key digest 0x%08x\n", key_digest);
}

static void spy_entry(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	printk("spy_thread (user, other domain): reading key at %p\n", (void *)secret_key);
	spy_loot = *(volatile const uint32_t *)secret_key;
	/* only reached if the PMP did not stop the read */
	spy_read_key = true;
	printk("spy_thread: read 0x%08x\n", spy_loot);
}

void k_sys_fatal_error_handler(unsigned int reason, const struct arch_esf *esf)
{
	struct k_thread *thread = k_current_get();

	ARG_UNUSED(esf);

#ifdef CONFIG_APP_TLS
	/* the TLS test's spy (src/tls_test.c) */
	if (tls_fault_hook(thread, reason)) {
		return;
	}
#endif
	if (thread != &spy_thread && thread != &key_thread) {
		k_fatal_halt(reason);
	}

	fault_mcause = csr_read(mcause) & CONFIG_RISCV_MCAUSE_EXCEPTION_MASK;
	fault_mtval = csr_read(mtval);
	if (thread == &spy_thread && reason == K_ERR_CPU_EXCEPTION) {
		spy_faulted = true;
		pmp_dump_user(thread);
	} else {
		unexpected_fault = true;
	}
	/* returning: Zephyr aborts the faulting thread only */
}

static int run_user_thread(struct k_thread *thread, k_thread_stack_t *stack, size_t stack_size,
			   k_thread_entry_t entry, struct k_mem_domain *domain, const char *name)
{
	k_tid_t tid = k_thread_create(thread, stack, stack_size, entry, NULL, NULL, NULL,
				      THREAD_PRIO, K_USER, K_FOREVER);
	int rc;

	k_thread_name_set(tid, name);
	rc = k_mem_domain_add_thread(domain, tid);
	if (rc != 0) {
		printk("isolation: k_mem_domain_add_thread(%s) failed: %d\n", name, rc);
		return rc;
	}
	k_thread_start(tid);
	return k_thread_join(tid, K_FOREVER);
}

int isolation_test(void)
{
	struct k_mem_partition *key_parts[] = { &key_part };
	struct k_mem_partition *spy_parts[] = { &spy_part };
	uint32_t expected_digest = digest(secret_key, KEY_LEN);
	int rc;

	printk("isolation: PMP slots %d, at most %d partitions per domain\n", CONFIG_PMP_SLOTS,
	       arch_mem_domain_max_partitions_get());
	printk("isolation: key at %p, key partition 0x%08lx+0x%zx, spy partition 0x%08lx+0x%zx\n",
	       (void *)secret_key, (unsigned long)key_part.start, key_part.size,
	       (unsigned long)spy_part.start, spy_part.size);

	rc = k_mem_domain_init(&key_domain, ARRAY_SIZE(key_parts), key_parts);
	if (rc == 0) {
		rc = k_mem_domain_init(&spy_domain, ARRAY_SIZE(spy_parts), spy_parts);
	}
	if (rc != 0) {
		printk("ISOLATION TEST: FAIL (k_mem_domain_init: %d)\n", rc);
		return rc;
	}

	rc = run_user_thread(&key_thread, key_stack, K_THREAD_STACK_SIZEOF(key_stack), key_entry,
			     &key_domain, "key_thread");
	if (rc == 0) {
		rc = run_user_thread(&spy_thread, spy_stack, K_THREAD_STACK_SIZEOF(spy_stack),
				     spy_entry, &spy_domain, "spy_thread");
	}
	if (rc != 0) {
		printk("ISOLATION TEST: FAIL (thread setup: %d)\n", rc);
		return rc;
	}

	if (unexpected_fault) {
		printk("ISOLATION TEST: FAIL (unexpected fault in key_thread, mcause %lu, mtval 0x%08lx)\n",
		       fault_mcause, fault_mtval);
		return -1;
	}
	if (key_digest != expected_digest) {
		printk("ISOLATION TEST: FAIL (key_thread digest 0x%08x, expected 0x%08x)\n",
		       key_digest, expected_digest);
		return -1;
	}
	if (spy_read_key) {
		printk("ISOLATION TEST: FAIL (spy read the key: 0x%08x)\n", spy_loot);
		return -1;
	}
	if (!spy_faulted) {
		printk("ISOLATION TEST: FAIL (spy_thread neither read the key nor faulted)\n");
		return -1;
	}
	if (fault_mcause != MCAUSE_LOAD_ACCESS_FAULT || fault_mtval != (unsigned long)secret_key) {
		printk("ISOLATION TEST: FAIL (wrong fault: mcause %lu, mtval 0x%08lx)\n",
		       fault_mcause, fault_mtval);
		return -1;
	}

	printk("isolation: spy_thread stopped by load access fault at 0x%08lx\n", fault_mtval);
	printk("ISOLATION TEST: PASS\n");
	return 0;
}
