# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.28)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(rocket_pqc)

target_sources(app PRIVATE
  src/main.c
  src/isolation.c
  src/pmp_dump.c
)
