# SPDX-License-Identifier: Apache-2.0

zephyr_include_directories(.)
set(SOC_LINKER_SCRIPT ${ZEPHYR_BASE}/include/zephyr/arch/riscv/common/linker.ld CACHE INTERNAL "")
if(CONFIG_POWEROFF OR CONFIG_TINYROCKET_PQC_HTIF_CONSOLE)
  zephyr_sources(htif.c)
endif()
