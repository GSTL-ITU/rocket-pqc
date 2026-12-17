# SPDX-License-Identifier: Apache-2.0
#
# Cross toolchain: the Zephyr SDK's riscv64-zephyr-elf GCC (in the
# rocket-pqc-zephyr image at /opt/zephyr-sdk), the compiler of the Zephyr
# builds, so that only the kernel differs between the two.

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv32)

if(NOT DEFINED ENV{ZEPHYR_SDK_INSTALL_DIR})
  set(ENV{ZEPHYR_SDK_INSTALL_DIR} /opt/zephyr-sdk)
endif()
set(_bin $ENV{ZEPHYR_SDK_INSTALL_DIR}/gnu/riscv64-zephyr-elf/bin/riscv64-zephyr-elf)

set(CMAKE_C_COMPILER ${_bin}-gcc)
set(CMAKE_ASM_COMPILER ${_bin}-gcc)
set(CMAKE_OBJCOPY ${_bin}-objcopy CACHE FILEPATH "")
set(CMAKE_SIZE ${_bin}-size CACHE FILEPATH "")

# no test executable can run on the build host
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
