/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * M5 (first step): a TLS 1.3 handshake in its own user-mode domain.
 *
 * A TLS client and server in one image (the core has no network interface),
 * records passed through memory, both ends stepped in turn so that the cycles
 * of each side are counted separately; then 1 KiB of application data from
 * the client to the server. Mbed TLS 4.1.1 / TF-PSA-Crypto 1.1.1, TLS 1.3
 * only: X25519 key exchange, ECDSA P-256 server certificate signed by a test
 * CA (src/tls_certs.c), AES-128-GCM. (Mbed TLS has no post-quantum key
 * exchange or signature in TLS yet: docs/EVALUATION.md.)
 *
 * Isolation: everything of the TLS stack is in tls_part, the partition of
 * the TLS thread's memory domain: Mbed TLS's and TF-PSA-Crypto's globals and
 * heap (app/CMakeLists.txt puts their libraries there), both ends' contexts,
 * the records, and the server's private key. A spy thread in another domain
 * then reads the private key and must be stopped by the PMP (load access
 * fault at the key's address), as in the isolation test (src/isolation.c,
 * whose fatal error handler calls tls_fault_hook()).
 *
 * Verdict: "TLS TEST: PASS" when the handshake completed as TLS 1.3, the data
 * arrived unchanged and the spy faulted on the key.
 */

#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/fatal.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/libc-hooks.h>
#include <zephyr/app_memory/app_memdomain.h>
#include <zephyr/arch/riscv/csr.h>
#include <zephyr/drivers/entropy.h>

#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/pk.h>
#include <mbedtls/memory_buffer_alloc.h>
#include <psa/crypto.h>

#include "tls_test.h"

#define TLS_STACK_SIZE  16384
#define SPY_STACK_SIZE  1024
#define MCAUSE_LOAD_ACCESS_FAULT 5

K_APPMEM_PARTITION_DEFINE(tls_part);
K_APPMEM_PARTITION_DEFINE(tls_spy_part);

extern const unsigned char tls_ca_der[], tls_srv_der[];
extern const size_t tls_ca_der_len, tls_srv_der_len, tls_srv_key_der_len;
extern unsigned char tls_srv_key_der[]; /* in tls_part (src/tls_certs.c) */

/* results, written by the TLS thread, read by tls_test() (M-mode) */
struct tls_result {
	int error;         /* 0, or the Mbed TLS error of the failing step */
	const char *step;  /* the failing step */
	uint32_t cycles_cli, cycles_srv, cycles_write, cycles_read;
	uint32_t bytes_cli, bytes_srv;
	size_t heap_peak, heap_blocks;
	bool tls13, data_ok;
	const char *suite;
};
K_APP_BMEM(tls_part) static struct tls_result res;

/* the memory "wire": one FIFO per direction */
struct pipe {
	unsigned char buf[8192];
	size_t head, tail;
};
struct ends {
	struct pipe *rx, *tx;
	uint32_t *bytes;
};
K_APP_BMEM(tls_part) static struct pipe c2s, s2c;
K_APP_DMEM(tls_part) static struct ends cli_ends = { &s2c, &c2s, &res.bytes_cli };
K_APP_DMEM(tls_part) static struct ends srv_ends = { &c2s, &s2c, &res.bytes_srv };

K_APP_BMEM(tls_part) static mbedtls_ssl_context cli, srv;
K_APP_BMEM(tls_part) static mbedtls_ssl_config ccfg, scfg;
K_APP_BMEM(tls_part) static mbedtls_x509_crt ca, srvcrt;
K_APP_BMEM(tls_part) static mbedtls_pk_context srvkey;
K_APP_DMEM(tls_part) static uint16_t groups[] = { MBEDTLS_SSL_IANA_TLS_GROUP_X25519, 0 };
K_APP_BMEM(tls_part) static uint8_t msg[1024], echo[1024];

/* spy: its own domain, outside tls_part */
K_APP_BMEM(tls_spy_part) static volatile uint32_t spy_loot;
K_APP_BMEM(tls_spy_part) static volatile bool spy_read_key;

static struct k_mem_domain tls_domain, spy_domain;
K_THREAD_STACK_DEFINE(tls_stack, TLS_STACK_SIZE);
K_THREAD_STACK_DEFINE(tls_spy_stack, SPY_STACK_SIZE);
static struct k_thread tls_thread, spy_thread;

/* written by the fatal error handler (M-mode) */
static volatile bool spy_faulted, tls_faulted;
static volatile unsigned long fault_mcause, fault_mtval;

/* the user-mode cycle counter (mcounteren set by main()) */
static inline uint32_t ts(void)
{
	return csr_read(cycle);
}

static int pipe_send(void *ctx, const unsigned char *b, size_t n)
{
	struct ends *e = ctx;
	struct pipe *p = e->tx;
	size_t room = sizeof(p->buf) - p->tail;

	if (room == 0) {
		return MBEDTLS_ERR_SSL_WANT_WRITE;
	}
	n = MIN(n, room);
	memcpy(p->buf + p->tail, b, n);
	p->tail += n;
	*e->bytes += n;
	return (int)n;
}

static int pipe_recv(void *ctx, unsigned char *b, size_t n)
{
	struct pipe *p = ((struct ends *)ctx)->rx;
	size_t avail = p->tail - p->head;

	if (avail == 0) {
		return MBEDTLS_ERR_SSL_WANT_READ;
	}
	n = MIN(n, avail);
	memcpy(b, p->buf + p->head, n);
	p->head += n;
	if (p->head == p->tail) {
		p->head = p->tail = 0;
	}
	return (int)n;
}

#define TRY(step_name, expr)                      \
	do {                                      \
		int ret_ = (expr);                \
		if (ret_ != 0) {                  \
			res.error = ret_;         \
			res.step = step_name;     \
			return;                   \
		}                                 \
	} while (0)

static bool want(int ret)
{
	return ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE;
}

/* the TLS thread (user mode, TLS domain) */
static void tls_entry(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);
	uint32_t t;
	int ret;

	TRY("psa_crypto_init", psa_crypto_init());

	mbedtls_x509_crt_init(&ca);
	mbedtls_x509_crt_init(&srvcrt);
	mbedtls_pk_init(&srvkey);
	TRY("ca", mbedtls_x509_crt_parse_der(&ca, tls_ca_der, tls_ca_der_len));
	TRY("server certificate", mbedtls_x509_crt_parse_der(&srvcrt, tls_srv_der, tls_srv_der_len));
	TRY("server key", mbedtls_pk_parse_key(&srvkey, tls_srv_key_der, tls_srv_key_der_len, NULL, 0));

	mbedtls_ssl_config_init(&ccfg);
	mbedtls_ssl_config_init(&scfg);
	TRY("client config", mbedtls_ssl_config_defaults(&ccfg, MBEDTLS_SSL_IS_CLIENT,
			MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT));
	TRY("server config", mbedtls_ssl_config_defaults(&scfg, MBEDTLS_SSL_IS_SERVER,
			MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT));
	mbedtls_ssl_conf_min_tls_version(&ccfg, MBEDTLS_SSL_VERSION_TLS1_3);
	mbedtls_ssl_conf_max_tls_version(&ccfg, MBEDTLS_SSL_VERSION_TLS1_3);
	mbedtls_ssl_conf_min_tls_version(&scfg, MBEDTLS_SSL_VERSION_TLS1_3);
	mbedtls_ssl_conf_max_tls_version(&scfg, MBEDTLS_SSL_VERSION_TLS1_3);
	mbedtls_ssl_conf_groups(&ccfg, groups);
	mbedtls_ssl_conf_groups(&scfg, groups);
	mbedtls_ssl_conf_authmode(&ccfg, MBEDTLS_SSL_VERIFY_REQUIRED);
	mbedtls_ssl_conf_ca_chain(&ccfg, &ca, NULL);
	TRY("own certificate", mbedtls_ssl_conf_own_cert(&scfg, &srvcrt, &srvkey));

	mbedtls_ssl_init(&cli);
	mbedtls_ssl_init(&srv);
	TRY("client setup", mbedtls_ssl_setup(&cli, &ccfg));
	TRY("server setup", mbedtls_ssl_setup(&srv, &scfg));
	TRY("hostname", mbedtls_ssl_set_hostname(&cli, "rocket-pqc-server"));
	mbedtls_ssl_set_bio(&cli, &cli_ends, pipe_send, pipe_recv, NULL);
	mbedtls_ssl_set_bio(&srv, &srv_ends, pipe_send, pipe_recv, NULL);

	/* the handshake: step both ends until both are done */
	for (int steps = 0; !mbedtls_ssl_is_handshake_over(&cli) ||
			    !mbedtls_ssl_is_handshake_over(&srv); steps++) {
		if (steps > 1000) {
			TRY("handshake stalled", -1);
		}
		if (!mbedtls_ssl_is_handshake_over(&cli)) {
			t = ts();
			ret = mbedtls_ssl_handshake_step(&cli);
			res.cycles_cli += ts() - t;
			if (ret != 0 && !want(ret)) {
				TRY("client handshake", ret);
			}
		}
		if (!mbedtls_ssl_is_handshake_over(&srv)) {
			t = ts();
			ret = mbedtls_ssl_handshake_step(&srv);
			res.cycles_srv += ts() - t;
			if (ret != 0 && !want(ret)) {
				TRY("server handshake", ret);
			}
		}
	}
	res.tls13 = mbedtls_ssl_get_version_number(&cli) == MBEDTLS_SSL_VERSION_TLS1_3;
	res.suite = mbedtls_ssl_get_ciphersuite(&cli);

	/* 1 KiB of application data, client to server */
	for (size_t i = 0; i < sizeof(msg); i++) {
		msg[i] = (uint8_t)(i * 7 + 1);
	}
	t = ts();
	ret = mbedtls_ssl_write(&cli, msg, sizeof(msg));
	res.cycles_write = ts() - t;
	if (ret != (int)sizeof(msg)) {
		TRY("client write", ret < 0 ? ret : -1);
	}
	size_t got = 0;

	t = ts();
	while (got < sizeof(echo)) {
		ret = mbedtls_ssl_read(&srv, echo + got, sizeof(echo) - got);
		if (want(ret) || ret == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) {
			continue;
		}
		if (ret <= 0) {
			TRY("server read", ret < 0 ? ret : -1);
		}
		got += ret;
	}
	res.cycles_read = ts() - t;
	res.data_ok = memcmp(msg, echo, sizeof(msg)) == 0;

	mbedtls_memory_buffer_alloc_max_get(&res.heap_peak, &res.heap_blocks);
}

/* the spy (user mode, its own domain): reads the server's private key */
static void spy_entry(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	printk("tls_spy (user, other domain): reading the server key at %p\n",
	       (void *)tls_srv_key_der);
	spy_loot = *(volatile const uint32_t *)tls_srv_key_der;
	spy_read_key = true; /* only reached if the PMP did not stop the read */
}

bool tls_fault_hook(struct k_thread *thread, unsigned int reason)
{
	if (thread == &spy_thread && reason == K_ERR_CPU_EXCEPTION) {
		fault_mcause = csr_read(mcause) & CONFIG_RISCV_MCAUSE_EXCEPTION_MASK;
		fault_mtval = csr_read(mtval);
		spy_faulted = true;
		return true;
	}
	if (thread == &tls_thread) {
		tls_faulted = true;
		return true;
	}
	return false;
}

static int run_user(struct k_thread *thread, k_thread_stack_t *stack, size_t size,
		    k_thread_entry_t entry, struct k_mem_domain *domain, const char *name)
{
	k_tid_t tid = k_thread_create(thread, stack, size, entry, NULL, NULL, NULL,
				      K_PRIO_PREEMPT(1), K_USER, K_FOREVER);
	int rc;

	k_thread_name_set(tid, name);
#ifdef CONFIG_ENTROPY_HAS_DRIVER
	/* the TLS stack's randomness: Zephyr's Mbed TLS glue reads the entropy
	 * device through system calls, which check the thread's permission */
	if (thread == &tls_thread) {
		k_object_access_grant(entropy_get_default_device(), tid);
	}
#endif
	rc = k_mem_domain_add_thread(domain, tid);
	if (rc == 0) {
		k_thread_start(tid);
		rc = k_thread_join(tid, K_FOREVER);
	}
	return rc;
}

int tls_test(void)
{
	struct k_mem_partition *tls_parts[] = {
		&tls_part,
#ifdef Z_LIBC_PARTITION_EXISTS
		&z_libc_partition,
#endif
	};
	struct k_mem_partition *spy_parts[] = { &tls_spy_part };
	size_t unused;
	int rc;

	printk("tls: TLS domain: tls_part 0x%08lx+0x%zx (Mbed TLS state and heap %u B, "
	       "contexts, server key at %p)\n", (unsigned long)tls_part.start, tls_part.size,
	       (unsigned int)CONFIG_MBEDTLS_HEAP_SIZE, (void *)tls_srv_key_der);

	rc = k_mem_domain_init(&tls_domain, ARRAY_SIZE(tls_parts), tls_parts);
	if (rc == 0) {
		rc = k_mem_domain_init(&spy_domain, ARRAY_SIZE(spy_parts), spy_parts);
	}
	if (rc == 0) {
		rc = run_user(&tls_thread, tls_stack, K_THREAD_STACK_SIZEOF(tls_stack), tls_entry,
			      &tls_domain, "tls_thread");
	}
	if (rc != 0) {
		printk("TLS TEST: FAIL (thread setup: %d)\n", rc);
		return -1;
	}
	if (tls_faulted) {
		printk("TLS TEST: FAIL (tls_thread faulted)\n");
		return -1;
	}
	if (res.error != 0) {
		printk("TLS TEST: FAIL (%s: -0x%04x)\n", res.step, (unsigned int)-res.error);
		return -1;
	}

	printk("tls: handshake done: %s, %s\n", res.tls13 ? "TLSv1.3" : "not TLS 1.3",
	       res.suite);
	printk("tls cycles handshake_client %u\n", res.cycles_cli);
	printk("tls cycles handshake_server %u\n", res.cycles_srv);
	printk("tls cycles record_1k_encrypt %u\n", res.cycles_write);
	printk("tls cycles record_1k_decrypt %u\n", res.cycles_read);
	printk("tls bytes client_to_server %u server_to_client %u\n", res.bytes_cli,
	       res.bytes_srv);
	printk("tls heap_peak %u blocks %u of %u\n", (unsigned int)res.heap_peak,
	       (unsigned int)res.heap_blocks, (unsigned int)CONFIG_MBEDTLS_HEAP_SIZE);
	if (k_thread_stack_space_get(&tls_thread, &unused) == 0) {
		printk("tls stack %u of %u bytes used\n",
		       (unsigned int)(tls_thread.stack_info.size - unused),
		       (unsigned int)tls_thread.stack_info.size);
	}

	rc = run_user(&spy_thread, tls_spy_stack, K_THREAD_STACK_SIZEOF(tls_spy_stack), spy_entry,
		      &spy_domain, "tls_spy");
	if (rc != 0) {
		printk("TLS TEST: FAIL (spy setup: %d)\n", rc);
		return -1;
	}
	if (!res.tls13 || !res.data_ok) {
		printk("TLS TEST: FAIL (%s)\n", res.tls13 ? "data differs" : "not TLS 1.3");
		return -1;
	}
	if (spy_read_key) {
		printk("TLS TEST: FAIL (the spy read the server key: 0x%08x)\n", spy_loot);
		return -1;
	}
	if (!spy_faulted || fault_mcause != MCAUSE_LOAD_ACCESS_FAULT ||
	    fault_mtval != (unsigned long)tls_srv_key_der) {
		printk("TLS TEST: FAIL (spy: faulted %d, mcause %lu, mtval 0x%08lx)\n",
		       spy_faulted, fault_mcause, fault_mtval);
		return -1;
	}
	printk("tls: tls_spy stopped by load access fault at 0x%08lx (the server key)\n",
	       fault_mtval);
	printk("TLS TEST: PASS\n");
	return 0;
}
