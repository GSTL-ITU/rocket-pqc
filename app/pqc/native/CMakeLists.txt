# SPDX-License-Identifier: Apache-2.0
#
# The PQC harnesses built natively (make pqc-native): their digest lines are
# the known answers the Zephyr build must reproduce (app/pqc/pqc_expected.h).
# Same sources and defines as the Zephyr build, without the per-scheme
# renames (each scheme is its own program here).

cmake_minimum_required(VERSION 3.20)
project(pqc_native C)

include(${CMAKE_CURRENT_LIST_DIR}/../pqc_sources.cmake)

foreach(scheme ${PQC_SCHEMES})
  add_executable(${scheme} ${PQC_${scheme}_SRCS})
  target_include_directories(${scheme} PRIVATE ${PQC_BENCH_DIR})
  target_compile_definitions(${scheme} PRIVATE ${PQC_${scheme}_DEFS} RUNS=1)
  target_compile_options(${scheme} PRIVATE -O2)
endforeach()
