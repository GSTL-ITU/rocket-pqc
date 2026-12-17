# rocket-pqc: Zephyr on a TinyRocket-class Rocket core (RV32, M+U, PMP).
#
# Every tool runs inside the Docker images (docker/Dockerfile). On the host the
# commands are wrapped in `docker run`; inside the container (make shell, the
# dev container) they run directly. ROCKET_PQC_CONTAINER=1 also makes them run
# directly on a host that has the tools installed.
#
# The west workspace (T2 topology) is the folder above this repository. In the
# container it is the named volume $(WS_VOLUME) at /workspace, with this
# repository mounted at /workspace/rocket-pqc; zephyr/ and modules/ stay in the
# volume. The dev containers use the same volumes, so both share the checkout.

ZEPHYR_IMAGE ?= rocket-pqc-zephyr:latest
FULL_IMAGE   ?= rocket-pqc-full:latest
DOCKER       ?= docker
# resource limits: the machine is shared, so never all cores or all RAM
CPUS         ?= 8
MEMLIM       ?= 6g
MEMLIM_FULL  ?= 12g

BOARD        ?= qemu_riscv32
APP          ?= app
BUILD        ?= build/$(BOARD)
# extra CMake arguments for west build, e.g. WEST_ARGS=-DCONFIG_APP_PQC_MLDSA=n
WEST_ARGS    ?=
# check-*: the lines that must appear on the UART (docs/ROADMAP.md), separated
# by ";", and how long QEMU runs
EXPECT       ?= ISOLATION TEST: PASS;PQC KAT: PASS
QEMU_TIMEOUT ?= 20

# $(call check_log,<log>): CHECK PASS when the log has every EXPECT line
# (plain sh without single quotes: also usable inside sh -c '...')
check_log = missing=; list="$(EXPECT)"; IFS=";"; for e in $$list; do grep -qF "$$e" $(1) || missing="$$missing [$$e]"; done; \
    if [ -z "$$missing" ]; then echo "CHECK PASS"; else echo "CHECK FAIL: missing$$missing"; exit 1; fi

WS_VOLUME       = rocket-pqc-west
CCACHE_VOLUME   = rocket-pqc-ccache
CONDA_ENVS_VOL  = rocket-pqc-conda-envs
CONDA_PKGS_VOL  = rocket-pqc-conda-pkgs
COURSIER_VOLUME = rocket-pqc-coursier

ZEPHYR_VERSION := $(shell awk '/- name: zephyr/{f=1} f && /revision:/{print $$2; exit}' west.yml)

# -t only when make runs in a terminal; label=disable: hosts with SELinux
# enforcing in Docker (Fedora) would otherwise refuse the bind mount
TTY := $(shell [ -t 0 ] && echo -t)
DOCKER_COMMON = $(DOCKER) run --rm -i $(TTY) --security-opt label=disable --cpus=$(CPUS) \
    -u $(shell id -u):$(shell id -g) -e HOME=/home/ubuntu \
    -v $(WS_VOLUME):/workspace -v $(CCACHE_VOLUME):/home/ubuntu/.cache/ccache \
    -v $(CURDIR):/workspace/rocket-pqc -w /workspace/rocket-pqc
DOCKER_ZEPHYR = $(DOCKER_COMMON) --memory=$(MEMLIM) $(ZEPHYR_IMAGE)
DOCKER_FULL_OPTS = $(DOCKER_COMMON) --memory=$(MEMLIM_FULL) \
    -v $(CONDA_ENVS_VOL):/opt/conda/envs -v $(CONDA_PKGS_VOL):/opt/conda/pkgs \
    -v $(COURSIER_VOLUME):/home/ubuntu/.cache/coursier
DOCKER_FULL   = $(DOCKER_FULL_OPTS) $(FULL_IMAGE)
# FPGA flow: the full image plus the host's Vivado, read-only at the same path
XILINX_DIR   ?= /xilinx/2025.2
DOCKER_FPGA   = $(DOCKER_FULL_OPTS) -v $(XILINX_DIR):$(XILINX_DIR):ro $(FULL_IMAGE)

ifdef ROCKET_PQC_CONTAINER
RUN      :=
RUN_FULL :=
RUN_FPGA :=
else
RUN       = $(DOCKER_ZEPHYR)
RUN_FULL  = $(DOCKER_FULL)
RUN_FPGA  = $(DOCKER_FPGA)
endif

.PHONY: help docker-build docker-build-full shell shell-full tool-versions ws build run-qemu check-qemu clean pqc-native \
        hw-setup hw-verilog hw-sim hw-run check-hw fpga-verilog fpga-bitstream fpga-program check-fpga \
        uart-tsi check-fpga-tsi freertos-build check-qemu-freertos check-fpga-tsi-freertos

help:
	@echo "make docker-build       Build the $(ZEPHYR_IMAGE) image (Zephyr $(ZEPHYR_VERSION))"
	@echo "make docker-build-full  Build $(FULL_IMAGE) (+ Chipyard prerequisites)"
	@echo "make shell              Interactive shell in the zephyr image (shell-full: full image)"
	@echo "make tool-versions      Versions of the tools in the image"
	@echo "make ws                 West workspace: west init (once) + west update"
	@echo "make build              west build -b $(BOARD) $(APP) into $(BUILD)"
	@echo "make run-qemu           Run the build in QEMU (exit: Ctrl-A x)"
	@echo "make check-qemu         Run QEMU for $(QEMU_TIMEOUT) s and look for: $(EXPECT)"
	@echo "make pqc-native         PQC harnesses built natively: known answers in app/pqc/pqc_expected.h"
	@echo "make clean              Remove build/"
	@echo "make hw-setup           Chipyard: checkout, conda environment, toolchain, Scala (full image, long)"
	@echo "make hw-verilog         Elaborate HW_CONFIG=$(HW_CONFIG): Verilog + DTS in $(HW_GEN)"
	@echo "make hw-sim             Build its Verilator simulator"
	@echo "make hw-run             Run the $(HW_BOARD) build's zephyr.elf in the simulator"
	@echo "make check-hw           Build for $(HW_BOARD), simulate, look for: $(EXPECT)"
	@echo "make fpga-verilog       Elaborate FPGA_CONFIG=$(FPGA_CONFIG) for the Nexys Video"
	@echo "make fpga-bitstream     Zephyr ($(FPGA_BOARD)) in the scratchpad, Vivado: bitstream, reports"
	@echo "make fpga-program       Program the Nexys Video over JTAG (host Vivado)"
	@echo "make check-fpga         Program, read the USB-UART, look for: $(EXPECT)"
	@echo "make check-fpga-tsi     UART-TSI variant: program, load zephyr.elf with uart_tsi, check"
	@echo "make freertos-build     FreeRTOS PQC build (freertos/) for FRTOS_BOARD=$(FRTOS_BOARD) into $(FRTOS_BUILD)"
	@echo "make check-qemu-freertos   ... on QEMU virt, look for: PQC KAT: PASS"
	@echo "make check-fpga-tsi-freertos ... on the Nexys Video over UART-TSI (TSI bitstream, no rebuild)"
	@echo "BOARD=$(BOARD) APP=$(APP) BUILD=$(BUILD)"

docker-build:
	$(DOCKER) build --target zephyr -t $(ZEPHYR_IMAGE) -f docker/Dockerfile .

docker-build-full:
	$(DOCKER) build --target full -t $(FULL_IMAGE) -f docker/Dockerfile .

shell:
	$(DOCKER_ZEPHYR) bash

shell-full:
	$(DOCKER_FULL) bash

tool-versions:
	$(RUN) sh -c 'west --version; cmake --version | head -1; echo "ninja $$(ninja --version)"; dtc --version; \
	    $$ZEPHYR_SDK_INSTALL_DIR/gnu/riscv64-zephyr-elf/bin/riscv64-zephyr-elf-gcc --version | head -1; \
	    $$ZEPHYR_SDK_INSTALL_DIR/hosttools/sysroots/x86_64-pokysdk-linux/usr/bin/qemu-system-riscv32 --version | head -1; \
	    python3 --version; echo "Zephyr $$(cat /etc/zephyr-version), SDK $$(cat /etc/zephyr-sdk-version)"'

# west init only the first time; --narrow and depth 1: no history, a fraction of the download
ws:
	$(RUN) sh -c 'cd /workspace && { [ -d .west ] || west init -l rocket-pqc; } \
	    && west update --narrow -o=--depth=1'

build:
	$(RUN) west build -p auto -b $(BOARD) -d $(BUILD) $(APP) $(if $(WEST_ARGS),-- $(WEST_ARGS))

run-qemu:
	$(RUN) west build -d $(BUILD) -t run

# M4: the PQC harnesses built natively (gcc in the zephyr image) and run;
# their digests become app/pqc/pqc_expected.h, the known answers of the
# Zephyr build. Run again after changing the library or the harness list.
PQC_NATIVE = build/pqc-native
pqc-native:
	$(RUN) sh -c 'cmake -S app/pqc/native -B $(PQC_NATIVE) -G Ninja >/dev/null && ninja -C $(PQC_NATIVE) && \
	    for s in mlkem768 mldsa44; do $(PQC_NATIVE)/$$s > $(PQC_NATIVE)/$$s.log || exit 1; done && \
	    python3 app/pqc/expected_digests.py mlkem768=$(PQC_NATIVE)/mlkem768.log \
	        mldsa44=$(PQC_NATIVE)/mldsa44.log > app/pqc/pqc_expected.h.tmp && \
	    mv app/pqc/pqc_expected.h.tmp app/pqc/pqc_expected.h && cat app/pqc/pqc_expected.h'

# QEMU does not exit by itself: timeout stops it, the log is kept in $(BUILD)/qemu.log
check-qemu:
	$(RUN) sh -c 'timeout $(QEMU_TIMEOUT) west build -d $(BUILD) -t run </dev/null >$(BUILD)/qemu.log 2>&1; \
	    cat $(BUILD)/qemu.log; \
	    $(call check_log,$(BUILD)/qemu.log)'

clean:
	rm -rf build

# ---- FreeRTOS (freertos/, docs/FREERTOS.md) ----------------------------------

# FRTOS_BOARD: qemu_virt or nexys_video_tsi; FRTOS_ARGS: extra CMake options,
# e.g. -DFRTOS_PQC_OPT=-Os -DFRTOS_RAM_KIB=128 -DFRTOS_TIME_SLICING=OFF.
# --fresh: every build has exactly the options given (no leftovers in the cache)
FRTOS_BOARD  ?= qemu_virt
FRTOS_BUILD  ?= build/freertos-$(FRTOS_BOARD)
FRTOS_ARGS   ?=
FRTOS_ELF     = $(FRTOS_BUILD)/freertos.elf
QEMU_RV32     = $$ZEPHYR_SDK_INSTALL_DIR/hosttools/sysroots/x86_64-pokysdk-linux/usr/bin/qemu-system-riscv32

freertos-build:
	$(RUN) sh -c 'cmake --fresh -S freertos -B $(FRTOS_BUILD) -G Ninja -DFRTOS_BOARD=$(FRTOS_BOARD) $(FRTOS_ARGS) >/dev/null \
	    && ninja -C $(FRTOS_BUILD)'

# QEMU with the options of Zephyr's qemu_riscv32 (its build.ninja), so that
# minstret counts instructions (-icount) as in the Zephyr run; QEMU ends the
# run itself (SiFive test device), the timeout only catches a hang
QEMU_FRTOS_OPTS = -machine virt -bios none -m 256 \
    -cpu rv32i,i=on,m=on,a=on,f=on,d=on,c=on,zicsr=on,zifencei=on,zkr=on,pmp=on,u=on \
    -nographic -icount shift=6,align=off,sleep=off -rtc clock=vm -no-reboot -net none
check-qemu-freertos: FRTOS_BOARD = qemu_virt
check-qemu-freertos: EXPECT = PQC KAT: PASS
check-qemu-freertos: freertos-build
	$(RUN) sh -c 'timeout $(QEMU_TIMEOUT) $(QEMU_RV32) $(QEMU_FRTOS_OPTS) \
	        -kernel $(FRTOS_ELF) </dev/null >$(FRTOS_BUILD)/qemu.log 2>&1; \
	    cat $(FRTOS_BUILD)/qemu.log; \
	    $(call check_log,$(FRTOS_BUILD)/qemu.log)'

# the UART-TSI bitstream of check-fpga-tsi loads any ELF: no Vivado run
check-fpga-tsi-freertos: FRTOS_BOARD = nexys_video_tsi
check-fpga-tsi-freertos: EXPECT = PQC KAT: PASS
check-fpga-tsi-freertos: uart-tsi freertos-build
	@test -n "$(FPGA_TTY)" || { echo "no FT232R USB-UART found (FPGA_TTY)"; exit 1; }
	$(MAKE) --no-print-directory fpga-program FPGA_CONFIG=$(FPGA_TSI_CONFIG) \
	    > $(FRTOS_BUILD)/program.log 2>&1 || { tail $(FRTOS_BUILD)/program.log; exit 1; }
	$(DOCKER_FULL_OPTS) --device $(realpath $(FPGA_TTY)) $(FULL_IMAGE) bash -c 'source hw/env.sh && \
	    timeout $(FPGA_TSI_TIMEOUT) $(UART_TSI) +tty=$(realpath $(FPGA_TTY)) \
	        $(FRTOS_ELF) > $(FRTOS_BUILD)/uart.log 2>&1; \
	    rc=$$?; cat $(FRTOS_BUILD)/uart.log; \
	    if [ $$rc -ne 0 ]; then echo "CHECK FAIL: uart_tsi exit $$rc"; exit 1; fi; \
	    $(call check_log,$(FRTOS_BUILD)/uart.log)'

# ---- hardware (full image) -------------------------------------------------

# Chipyard config (hw/configs) and its Verilator flow; HW_JOBS: parallel jobs
HW_CONFIG    ?= TinyRocketPQCConfig
HW_JOBS      ?= 8
# Chipyard's default JVM heap is 8G; TinyRocket elaborates with much less
HW_JAVA_HEAP ?= 6G
HW_LONG_NAME  = chipyard.harness.TestHarness.$(HW_CONFIG)
HW_GEN        = hw/chipyard/sims/verilator/generated-src/$(HW_LONG_NAME)
HW_MAKE       = source hw/env.sh && make -C hw/chipyard/sims/verilator -j$(HW_JOBS) \
                CONFIG=$(HW_CONFIG) CONFIG_PACKAGE=rocketpqc JAVA_HEAP_SIZE=$(HW_JAVA_HEAP)

# log in build/hw-setup.log; pipefail keeps the script's exit status
hw-setup:
	@mkdir -p build
	$(RUN_FULL) bash -c 'set -o pipefail; export JAVA_HEAP_SIZE=$(HW_JAVA_HEAP); hw/setup.sh $(HW_SETUP_ARGS) 2>&1 | tee build/hw-setup.log'

hw-verilog:
	$(RUN_FULL) bash -c '$(HW_MAKE) verilog'
	@ls $(HW_GEN)/*.dts

hw-sim:
	$(RUN_FULL) bash -c '$(HW_MAKE)'

# Zephyr board for HW_CONFIG (boards/gstl) and its build directory
HW_BOARD     ?= tinyrocket_pqc
HW_BUILD     ?= build/$(HW_BOARD)
# The run ends when Zephyr calls sys_poweroff() (HTIF tohost, exit code 0);
# HW_TIMEOUT cycles is the limit if it never does (the simulator then fails).
HW_TIMEOUT   ?= 200000000
HW_RUN        = $(HW_MAKE) run-binary-fast BINARY=$$PWD/$(HW_BUILD)/zephyr/zephyr.elf TIMEOUT_CYCLES=$(HW_TIMEOUT)

# the simulator prints the UART; Chipyard's log is in hw/chipyard/sims/verilator/output/
hw-run:
	$(RUN_FULL) bash -c '$(HW_RUN)'

check-hw:
	$(MAKE) --no-print-directory build BOARD=$(HW_BOARD) BUILD=$(HW_BUILD)
	$(RUN_FULL) bash -c '$(HW_RUN) >$(HW_BUILD)/sim.log 2>&1; rc=$$?; \
	    cat $(HW_BUILD)/sim.log; \
	    if [ $$rc -ne 0 ]; then echo "CHECK FAIL: simulator exit $$rc"; exit 1; fi; \
	    $(call check_log,$(HW_BUILD)/sim.log)'

# ---- FPGA: Nexys Video (full image + Vivado from XILINX_DIR) ----------------

FPGA_CONFIG         ?= TinyRocketPQCNexysVideoConfig
FPGA_CONFIG_PACKAGE ?= rocketpqc.fpga
# Zephyr board whose zephyr.elf goes into the scratchpad (empty: none, e.g. for
# Chipyard's own configs, which load programs over UART-TSI)
FPGA_BOARD          ?= tinyrocket_pqc_nexys_video
FPGA_BUILD          ?= build/$(FPGA_BOARD)
FPGA_LONG_NAME       = chipyard.fpga.nexysvideo.NexysVideoHarness.$(FPGA_CONFIG)
FPGA_GEN             = hw/chipyard/fpga/generated-src/$(FPGA_LONG_NAME)
FPGA_BIT             = $(FPGA_GEN)/obj/NexysVideoHarness.bit
# the board's USB-UART (FT232R) on the host
FPGA_TTY            ?= $(firstword $(wildcard /dev/serial/by-id/usb-FTDI_FT232R_USB_UART_*))
FPGA_TIMEOUT        ?= 10
FPGA_JTAG_HZ        ?= 3000000
# hw/fpga/udev-stub: Vivado's license code crashes in the container's libudev
# (after route_design); the stub, built with the system gcc, replaces it
FPGA_ENV             = mkdir -p build/udev-stub && \
                       gcc -shared -fPIC -O2 -Wl,-soname,libudev.so.1 \
                           -o build/udev-stub/libudev.so.1 hw/fpga/udev-stub/udev_stub.c && \
                       export LD_LIBRARY_PATH=$$PWD/build/udev-stub && \
                       source hw/env.sh && export PATH=$$PATH:$(XILINX_DIR)/Vivado/bin
FPGA_MAKE            = make -C hw/chipyard/fpga -j$(HW_JOBS) SUB_PROJECT=nexysvideo \
                       CONFIG=$(FPGA_CONFIG) CONFIG_PACKAGE=$(FPGA_CONFIG_PACKAGE) \
                       JAVA_HEAP_SIZE=$(HW_JAVA_HEAP)
# the ELF preloaded into the scratchpad: FPGA_BOARD's Zephyr build, or any
# other image (the configuration matrix passes FPGA_BOARD= FPGA_ELF=...)
FPGA_ELF            ?= $(if $(FPGA_BOARD),$(FPGA_BUILD)/zephyr/zephyr.elf)
FPGA_SPAD_INIT       = $(if $(FPGA_ELF),python3 hw/fpga/spad_init.py $(FPGA_GEN) $(FPGA_ELF),true)

fpga-verilog:
	$(RUN_FPGA) bash -c '$(FPGA_ENV) && $(FPGA_MAKE) verilog'
	@ls $(FPGA_GEN)/*.dts

# Zephyr for FPGA_BOARD, elaboration, the scratchpad image (hw/fpga/spad_init.py),
# then Vivado (always rerun: make cannot see a new image). Log in
# build/fpga-$(FPGA_CONFIG).log, reports in $(FPGA_GEN)/obj/report
fpga-bitstream:
	@mkdir -p build
	$(if $(FPGA_BOARD),$(MAKE) --no-print-directory build BOARD=$(FPGA_BOARD) BUILD=$(FPGA_BUILD))
	rm -f $(FPGA_BIT)
	$(RUN_FPGA) bash -c 'set -o pipefail; ($(FPGA_ENV) && $(FPGA_MAKE) verilog && \
	    $(FPGA_SPAD_INIT) && $(FPGA_MAKE) bitstream) 2>&1 | tee build/fpga-$(FPGA_CONFIG).log'

# on the host: JTAG and the USB-UART need the board's USB devices
fpga-program:
	$(XILINX_DIR)/Vivado/bin/vivado -nojournal -nolog -mode batch \
	    -source hw/fpga/program.tcl -tclargs $(FPGA_BIT) $(FPGA_JTAG_HZ)

# capture the USB-UART, program (Zephyr starts when configuration is done), keep
# reading for FPGA_TIMEOUT s, then look for EXPECT
check-fpga:
	@test -n "$(FPGA_TTY)" || { echo "no FT232R USB-UART found (FPGA_TTY)"; exit 1; }
	@mkdir -p $(FPGA_BUILD)
	@stty -F $(FPGA_TTY) 115200 raw -echo; \
	cat $(FPGA_TTY) > $(FPGA_BUILD)/uart.log & cat_pid=$$!; \
	if ! $(MAKE) --no-print-directory fpga-program > $(FPGA_BUILD)/program.log 2>&1; then \
	    kill $$cat_pid; tail $(FPGA_BUILD)/program.log; exit 1; fi; \
	sleep $(FPGA_TIMEOUT); kill $$cat_pid; \
	tr -d '\r' < $(FPGA_BUILD)/uart.log; \
	$(call check_log,$(FPGA_BUILD)/uart.log)

# ---- FPGA, the other way: programs loaded over UART-TSI ----------------------
# Chipyard's stock Nexys Video setup: the USB-UART is the host's TSI link,
# uart_tsi (fesvr) loads zephyr.elf and prints Zephyr's HTIF console. Build
# the bitstream once with
#   make fpga-bitstream FPGA_CONFIG=$(FPGA_TSI_CONFIG) FPGA_BOARD=
FPGA_TSI_CONFIG ?= TinyRocketPQCNexysVideoTSIConfig
FPGA_TSI_BOARD  ?= tinyrocket_pqc_nexys_video_tsi
FPGA_TSI_TIMEOUT ?= 300
UART_TSI_DIR     = hw/chipyard/generators/testchipip
UART_TSI         = build/uart_tsi

# with the conda environment's compiler: libfesvr was built with it
uart-tsi:
	@mkdir -p build
	$(RUN_FULL) bash -c 'source hw/env.sh && x86_64-conda-linux-gnu-c++ -O2 -std=c++17 \
	    -I $(UART_TSI_DIR)/src/main/resources/testchipip/csrc -I $$RISCV/include \
	    -o $(UART_TSI) $(UART_TSI_DIR)/uart_tsi/testchip_uart_tsi.cc \
	    $(UART_TSI_DIR)/src/main/resources/testchipip/csrc/testchip_tsi.cc \
	    $(UART_TSI_DIR)/src/main/resources/testchipip/csrc/testchip_htif.cc \
	    -L $$RISCV/lib -Wl,-rpath,$$RISCV/lib -lfesvr -lpthread'

check-fpga-tsi: uart-tsi
	@test -n "$(FPGA_TTY)" || { echo "no FT232R USB-UART found (FPGA_TTY)"; exit 1; }
	$(MAKE) --no-print-directory build BOARD=$(FPGA_TSI_BOARD) BUILD=build/$(FPGA_TSI_BOARD)
	$(MAKE) --no-print-directory fpga-program FPGA_CONFIG=$(FPGA_TSI_CONFIG) \
	    > build/$(FPGA_TSI_BOARD)/program.log 2>&1 || { tail build/$(FPGA_TSI_BOARD)/program.log; exit 1; }
	$(DOCKER_FULL_OPTS) --device $(realpath $(FPGA_TTY)) $(FULL_IMAGE) bash -c 'source hw/env.sh && \
	    timeout $(FPGA_TSI_TIMEOUT) $(UART_TSI) +tty=$(realpath $(FPGA_TTY)) \
	        build/$(FPGA_TSI_BOARD)/zephyr/zephyr.elf > build/$(FPGA_TSI_BOARD)/uart.log 2>&1; \
	    rc=$$?; cat build/$(FPGA_TSI_BOARD)/uart.log; \
	    if [ $$rc -ne 0 ]; then echo "CHECK FAIL: uart_tsi exit $$rc"; exit 1; fi; \
	    $(call check_log,build/$(FPGA_TSI_BOARD)/uart.log)'

# ---- the configuration matrix (docs/EVALUATION.md) --------------------------
# Five software configurations, each on the smallest Nexys Video core it runs
# on, with its program preloaded in the bitstream (SiFive UART console):
#
#   bare          FreeRTOS tree without the kernel   no PMP, M only, 128 KiB
#   freertos      FreeRTOS                           no PMP, M only, 128 KiB
#   zephyr        Zephyr, no userspace, no PMP       no PMP, M only, 128 KiB
#   zephyr-u      Zephyr + userspace: PQC in its     8 PMPs, M+U,    512 KiB
#                 own user-mode domain
#   zephyr-u-tls  zephyr-u + TLS 1.3 (Mbed TLS) in   8 PMPs, M+U,    512 KiB
#                 its own user-mode domain
#
#   make cfg CFG=<cfg>      image, bitstream, board run (cfg-sw, cfg-bit, cfg-run)
#   make cfg-qemu CFG=<cfg> the image's QEMU counterpart (no board needed)
#   make matrix             every configuration, then make results
#   make matrix-qemu        every configuration's QEMU counterpart
#   make overnight          both in the background, log in build/matrix.log
#   make results            tables from build/cfg/*: build/results/results.{json,md}
#
# Everything of a configuration lands in build/cfg/<cfg>/: image.elf, size.txt,
# bit/ (bitstream, Vivado reports), uart.log.

CONFIGS ?= bare freertos zephyr zephyr-u zephyr-u-tls
CFG     ?= freertos
# the PQC library's optimization in every configuration: -Os is the fastest
# on TinyRocket (docs/ROADMAP.md, M4a)
PQC_OPT ?= -Os

CFG_bare_OS           = freertos
CFG_bare_ARGS         = -DFRTOS_NO_KERNEL=ON
CFG_bare_CORE         = TinyRocketPQCNoPMP128KNexysVideoConfig
CFG_bare_SPAD         = 128
CFG_freertos_OS       = freertos
CFG_freertos_ARGS     = -DFRTOS_TIME_SLICING=OFF
CFG_freertos_CORE     = TinyRocketPQCNoPMP128KNexysVideoConfig
CFG_freertos_SPAD     = 128
CFG_zephyr_OS         = zephyr
CFG_zephyr_ARGS       = -DEXTRA_CONF_FILE=conf/nopmp.conf
CFG_zephyr_CORE       = TinyRocketPQCNoPMP128KNexysVideoConfig
CFG_zephyr_SPAD       = 128
CFG_zephyr-u_OS       = zephyr
CFG_zephyr-u_ARGS     =
CFG_zephyr-u_CORE     = TinyRocketPQC256KNexysVideoConfig
CFG_zephyr-u_SPAD     = 256
CFG_zephyr-u-tls_OS   = zephyr
CFG_zephyr-u-tls_ARGS = -DEXTRA_CONF_FILE=conf/tls.conf
CFG_zephyr-u-tls_CORE = TinyRocketPQCNexysVideoConfig
CFG_zephyr-u-tls_SPAD = 512

CFG_OS    = $(CFG_$(CFG)_OS)
CFG_ARGS  = $(CFG_$(CFG)_ARGS)
CFG_CORE  = $(CFG_$(CFG)_CORE)
CFG_SPAD  = $(CFG_$(CFG)_SPAD)
CFG_DIR   = build/cfg/$(CFG)
CFG_ELF   = $(CFG_DIR)/image.elf
CFG_GEN   = hw/chipyard/fpga/generated-src/chipyard.fpga.nexysvideo.NexysVideoHarness.$(CFG_CORE)
# what the run must print: the PQC verdict, and each configuration's own
CFG_EXPECT = PQC KAT: PASS$(if $(filter zephyr-u%,$(CFG)),;ISOLATION TEST: PASS)$(if $(filter %-tls,$(CFG)),;TLS TEST: PASS)
CFG_TIMEOUT ?= 120
SDK_BIN      = $$ZEPHYR_SDK_INSTALL_DIR/gnu/riscv64-zephyr-elf/bin/riscv64-zephyr-elf

.PHONY: cfg cfg-sw cfg-bit cfg-run cfg-qemu cfg-check matrix matrix-qemu overnight results

cfg-check:
	@test -n "$(CFG_OS)" || { echo "CFG=$(CFG): not one of $(CONFIGS)"; exit 1; }

# the image for the preloaded Nexys Video core, linked for its scratchpad
# (the link fails if it does not fit), and its size
cfg-sw: cfg-check
	@mkdir -p $(CFG_DIR)
ifeq ($(CFG_OS),freertos)
	$(MAKE) --no-print-directory freertos-build FRTOS_BOARD=nexys_video FRTOS_BUILD=$(CFG_DIR)/sw \
	    FRTOS_ARGS="$(CFG_ARGS) -DFRTOS_PQC_OPT=$(PQC_OPT) -DFRTOS_RAM_KIB=$(CFG_SPAD)"
	cp $(CFG_DIR)/sw/freertos.elf $(CFG_ELF)
else
	$(MAKE) --no-print-directory build BOARD=tinyrocket_pqc_nexys_video BUILD=$(CFG_DIR)/sw \
	    WEST_ARGS='$(CFG_ARGS) -DEXTRA_DTC_OVERLAY_FILE=conf/spad$(CFG_SPAD)k.overlay -DCONFIG_APP_PQC_OPTIMIZATION=\"$(PQC_OPT)\"'
	cp $(CFG_DIR)/sw/zephyr/zephyr.elf $(CFG_ELF)
endif
	$(RUN) sh -c '$(SDK_BIN)-size $(CFG_ELF) > $(CFG_DIR)/size.txt && \
	    $(SDK_BIN)-nm $(CFG_ELF) | grep " _image_ram_end$$" >> $(CFG_DIR)/size.txt'
	echo "spad_kib $(CFG_SPAD)" >> $(CFG_DIR)/size.txt
	@$(RUN) sh -c '$(SDK_BIN)-nm $(CFG_ELF) | grep -q "^80000100 T __pqc_text_start$$"' || \
	    { echo "$(CFG): PQC code is not at 0x80000100 (app/pqc-text.ld, freertos/link.ld.in)"; exit 1; }
	@cat $(CFG_DIR)/size.txt

# bitstream of the configuration's core with its image in the scratchpad;
# the bitstream and Vivado's reports are copied out (several configurations
# share a core, i.e. Chipyard's output directory)
cfg-bit: cfg-check
	@test -f $(CFG_ELF) || { echo "$(CFG_ELF) missing: make cfg-sw CFG=$(CFG)"; exit 1; }
	$(MAKE) --no-print-directory fpga-bitstream FPGA_CONFIG=$(CFG_CORE) FPGA_BOARD= FPGA_ELF=$(CFG_ELF)
	mkdir -p $(CFG_DIR)/bit
	cp $(CFG_GEN)/obj/NexysVideoHarness.bit $(CFG_GEN)/obj/report/utilization.txt \
	    $(CFG_GEN)/obj/report/timing.txt $(CFG_DIR)/bit/
	cp build/fpga-$(CFG_CORE).log $(CFG_DIR)/bit/vivado.log
	echo $(CFG_CORE) > $(CFG_DIR)/bit/core.txt

# program the board, read the UART until the run's end line, check
cfg-run: EXPECT = $(CFG_EXPECT)
cfg-run: cfg-check
	@test -n "$(FPGA_TTY)" || { echo "no FT232R USB-UART found (FPGA_TTY)"; exit 1; }
	@test -f $(CFG_DIR)/bit/NexysVideoHarness.bit || { echo "no bitstream: make cfg-bit CFG=$(CFG)"; exit 1; }
	hw/fpga/uart_capture.sh $(FPGA_TTY) $(CFG_DIR)/uart.raw $(CFG_TIMEOUT) \
	    $(MAKE) --no-print-directory fpga-program FPGA_BIT=$(CFG_DIR)/bit/NexysVideoHarness.bit \
	    > $(CFG_DIR)/program.log 2>&1 || { tail $(CFG_DIR)/program.log; true; }
	@tr -d '\r' < $(CFG_DIR)/uart.raw > $(CFG_DIR)/uart.log; cat $(CFG_DIR)/uart.log
	@$(call check_log,$(CFG_DIR)/uart.log)

cfg: cfg-sw cfg-bit cfg-run

# QEMU counterpart of a configuration (instruction counts only): the FreeRTOS
# tree on virt, Zephyr on qemu_riscv32 (QEMU's SoC always has the PMP, so
# "zephyr" runs as nouser.conf there)
cfg-qemu: cfg-check
ifeq ($(CFG_OS),freertos)
	$(MAKE) --no-print-directory check-qemu-freertos FRTOS_BUILD=$(CFG_DIR)/qemu \
	    FRTOS_ARGS="$(CFG_ARGS) -DFRTOS_PQC_OPT=$(PQC_OPT)" QEMU_TIMEOUT=120
else
	$(MAKE) --no-print-directory build BUILD=$(CFG_DIR)/qemu \
	    WEST_ARGS='$(subst nopmp,nouser,$(CFG_ARGS)) -DCONFIG_APP_PQC_OPTIMIZATION=\"$(PQC_OPT)\"'
	$(MAKE) --no-print-directory check-qemu BUILD=$(CFG_DIR)/qemu QEMU_TIMEOUT=120 EXPECT='$(CFG_EXPECT)'
endif

# every configuration, one after the other (one Vivado run at a time); a
# failing configuration does not stop the others
matrix:
	@mkdir -p build
	@for c in $(CONFIGS); do \
	    echo "=== $$c: start $$(date '+%F %T')"; \
	    if $(MAKE) --no-print-directory cfg CFG=$$c > build/cfg-$$c.log 2>&1; \
	    then echo "=== $$c: PASS $$(date '+%T')"; else echo "=== $$c: FAIL, see build/cfg-$$c.log"; fi; \
	done
	$(MAKE) --no-print-directory results

# the QEMU counterparts of every configuration (instruction counts, verdicts)
matrix-qemu:
	@mkdir -p build
	@for c in $(CONFIGS); do \
	    if $(MAKE) --no-print-directory cfg-qemu CFG=$$c > build/cfg-$$c-qemu.log 2>&1; \
	    then echo "=== $$c (QEMU): PASS"; else echo "=== $$c (QEMU): FAIL, see build/cfg-$$c-qemu.log"; fi; \
	done

# everything, detached from the terminal (survives logging out): QEMU pass,
# then every configuration on the board, then the tables. ~40 min.
overnight:
	@mkdir -p build
	nohup sh -c '$(MAKE) --no-print-directory matrix-qemu CONFIGS="$(CONFIGS)"; \
	    $(MAKE) --no-print-directory matrix CONFIGS="$(CONFIGS)"' > build/matrix.log 2>&1 &
	@echo "started; follow with: tail -f build/matrix.log"

results:
	python3 hw/eval/results.py $(CONFIGS)
