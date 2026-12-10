# SPDX-License-Identifier: Apache-2.0
#
# The PQC harnesses of lib/common-pqc-lib-riscv (the HORNET ones: KeyGen,
# Encaps/Sign, Decaps/Verify timed, every output digested), as source lists.
# Used by the Zephyr build (app/CMakeLists.txt) and by the native reference
# build (app/pqc/native), so both compile exactly the same files.
#
# Per scheme: PQC_<scheme>_NAME (for messages), _DIR, _SRCS, _DEFS. The lists
# follow the harness Makefiles (<dir>/test/Makefile).

set(PQC_LIB ${CMAKE_CURRENT_LIST_DIR}/../../lib/common-pqc-lib-riscv)
set(PQC_BENCH_DIR ${PQC_LIB}/hornet)

set(PQC_SCHEMES mlkem768 mldsa44)

set(PQC_mlkem768_NAME "ML-KEM-768")
set(PQC_mlkem768_DIR ${PQC_LIB}/c-ml-kem-kyber/riscv-hornet)
set(PQC_mlkem768_SRCS
  test/hornet_kyber.c cbd.c fips202.c indcpa.c kem.c ntt.c poly.c polyvec.c
  randombytes.c reduce.c symmetric-shake.c verify.c)
set(PQC_mlkem768_DEFS KYBER_K=3)

set(PQC_mldsa44_NAME "ML-DSA-44")
set(PQC_mldsa44_DIR ${PQC_LIB}/c-ml-dsa-dilithium/risc-v/hornet)
set(PQC_mldsa44_SRCS
  test/hornet_dilithium.c sign.c packing.c polyvec.c poly.c ntt.c reduce.c
  rounding.c randombytes.c fips202.c symmetric-shake.c)
set(PQC_mldsa44_DEFS DILITHIUM_MODE=2)

foreach(scheme ${PQC_SCHEMES})
  list(TRANSFORM PQC_${scheme}_SRCS PREPEND ${PQC_${scheme}_DIR}/)
endforeach()
