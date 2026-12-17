# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.28)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(rocket_pqc)

target_sources(app PRIVATE src/main.c)

# user stacks first in .noinit (app/stacks-first.ld, CONFIG_NOINIT_SNIPPET_FIRST)
if(CONFIG_USERSPACE)
  zephyr_linker_sources(NOINIT stacks-first.ld)
  zephyr_linker_sources(SECTIONS stacks-range.ld)
endif()
target_sources_ifdef(CONFIG_APP_ISOLATION_TEST app PRIVATE
  src/isolation.c
  src/pmp_dump.c
)

# M4: the PQC harnesses of lib/common-pqc-lib-riscv, one Zephyr library per
# scheme. Both schemes define randombytes() (each with its own deterministic
# generator) and each harness has a main(), so both are renamed per scheme;
# the library's sources are compiled unchanged. bench.h takes its counters
# and printf from app/pqc/bench_zephyr.h (BENCH_PLATFORM).
if(CONFIG_APP_PQC_KAT)
  include(pqc/pqc_sources.cmake)
  set(schemes mlkem768)
  if(CONFIG_APP_PQC_MLDSA)
    list(APPEND schemes mldsa44)
  endif()
  # a static library per scheme, compiled with Zephyr's flags (zephyr_interface)
  foreach(scheme ${schemes})
    add_library(pqc_${scheme} STATIC ${PQC_${scheme}_SRCS})
    target_link_libraries(pqc_${scheme} PRIVATE zephyr_interface)
    # CONFIG_APP_PQC_OPTIMIZATION (-O3, as in the HORNET and CVA6 runs). As a
    # source property: those come after zephyr_interface's -Os on the
    # command line (a target option would come before it and lose).
    set_source_files_properties(${PQC_${scheme}_SRCS} TARGET_DIRECTORY app
      PROPERTIES COMPILE_OPTIONS ${CONFIG_APP_PQC_OPTIMIZATION})
    target_include_directories(pqc_${scheme} PRIVATE ${PQC_BENCH_DIR} pqc)
    target_compile_definitions(pqc_${scheme} PRIVATE ${PQC_${scheme}_DEFS} RUNS=1
      "BENCH_PLATFORM=\"bench_zephyr.h\""
      main=pqc_${scheme}_main randombytes=pqc_${scheme}_randombytes)
    target_link_libraries(app PRIVATE pqc_${scheme})
  endforeach()
  # M4b: the libraries' globals (keys, state) into pqc_part (src/pqc_user.c),
  # the memory domain of the PQC user thread (zephyr_library_app_memory()
  # does the same for Zephyr libraries)
  if(CONFIG_APP_PQC_USER)
    foreach(scheme ${schemes})
      set_property(TARGET zephyr_property_target APPEND PROPERTY COMPILE_OPTIONS
        "-l" $<TARGET_FILE_NAME:pqc_${scheme}> "pqc_part")
    endforeach()
    target_sources(app PRIVATE src/pqc_user.c)
    zephyr_linker_sources(RAM_SECTIONS pqc-stack.ld)
  endif()
  target_sources(app PRIVATE src/pqc_kat.c)
  # PQC code at the same address in every image (I-cache sets): pqc-text.ld
  zephyr_linker_sources(ROM_START pqc-text.ld)
  target_include_directories(app PRIVATE pqc)
endif()

# M5: TLS 1.3 in its own user-mode domain (src/tls_test.c, app/conf/tls.conf).
# All globals of Mbed TLS, TF-PSA-Crypto and Zephyr's glue (its heap) go into
# tls_part, the TLS thread's partition, so that the user thread can use them
# and no other user thread can.
if(CONFIG_APP_TLS)
  target_sources(app PRIVATE src/tls_test.c src/tls_certs.c)
  foreach(lib mbedtls mbedx509 tfpsacrypto builtin p256-m everest pqcp extras
              platform utilities modules__mbedtls)
    # only real archives (some of these are object libraries inside tfpsacrypto)
    if(TARGET ${lib})
      get_target_property(type ${lib} TYPE)
    endif()
    if(TARGET ${lib} AND type STREQUAL "STATIC_LIBRARY")
      set_property(TARGET zephyr_property_target APPEND PROPERTY COMPILE_OPTIONS
        "-l" $<TARGET_FILE_NAME:${lib}> "tls_part")
    endif()
  endforeach()
endif()
