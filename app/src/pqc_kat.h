/* SPDX-License-Identifier: Apache-2.0 */
#ifndef PQC_KAT_H
#define PQC_KAT_H

/* Runs the PQC harnesses and prints "PQC KAT: PASS" or "PQC KAT: FAIL (...)"; 0 on PASS */
int pqc_kat(void);
/* pqc_kat() in a user thread in its own memory domain (src/pqc_user.c) */
int pqc_kat_user(void);

#endif
