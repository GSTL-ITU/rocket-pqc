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
# container memory limits (Chipyard's sbt uses an 8 GB JVM heap)
MEMLIM       ?= 8g
MEMLIM_FULL  ?= 16g

BOARD        ?= qemu_riscv32
APP          ?= app
BUILD        ?= build/$(BOARD)
# check-qemu: the line that must appear on the UART (docs/ROADMAP.md) and how long QEMU runs
EXPECT       ?= ISOLATION TEST: PASS
QEMU_TIMEOUT ?= 20

WS_VOLUME       = rocket-pqc-west
CCACHE_VOLUME   = rocket-pqc-ccache
CONDA_ENVS_VOL  = rocket-pqc-conda-envs
CONDA_PKGS_VOL  = rocket-pqc-conda-pkgs
COURSIER_VOLUME = rocket-pqc-coursier

ZEPHYR_VERSION := $(shell awk '/- name: zephyr/{f=1} f && /revision:/{print $$2; exit}' west.yml)

# -t only when make runs in a terminal; label=disable: hosts with SELinux
# enforcing in Docker (Fedora) would otherwise refuse the bind mount
TTY := $(shell [ -t 0 ] && echo -t)
DOCKER_COMMON = $(DOCKER) run --rm -i $(TTY) --security-opt label=disable \
    -u $(shell id -u):$(shell id -g) -e HOME=/home/ubuntu \
    -v $(WS_VOLUME):/workspace -v $(CCACHE_VOLUME):/home/ubuntu/.cache/ccache \
    -v $(CURDIR):/workspace/rocket-pqc -w /workspace/rocket-pqc
DOCKER_ZEPHYR = $(DOCKER_COMMON) --memory=$(MEMLIM) $(ZEPHYR_IMAGE)
DOCKER_FULL   = $(DOCKER_COMMON) --memory=$(MEMLIM_FULL) \
    -v $(CONDA_ENVS_VOL):/opt/conda/envs -v $(CONDA_PKGS_VOL):/opt/conda/pkgs \
    -v $(COURSIER_VOLUME):/home/ubuntu/.cache/coursier $(FULL_IMAGE)

ifdef ROCKET_PQC_CONTAINER
RUN :=
else
RUN  = $(DOCKER_ZEPHYR)
endif

.PHONY: help docker-build docker-build-full shell shell-full tool-versions ws build run-qemu check-qemu clean

help:
	@echo "make docker-build       Build the $(ZEPHYR_IMAGE) image (Zephyr $(ZEPHYR_VERSION))"
	@echo "make docker-build-full  Build $(FULL_IMAGE) (+ Chipyard prerequisites)"
	@echo "make shell              Interactive shell in the zephyr image (shell-full: full image)"
	@echo "make tool-versions      Versions of the tools in the image"
	@echo "make ws                 West workspace: west init (once) + west update"
	@echo "make build              west build -b $(BOARD) $(APP) into $(BUILD)"
	@echo "make run-qemu           Run the build in QEMU (exit: Ctrl-A x)"
	@echo "make check-qemu         Run QEMU for $(QEMU_TIMEOUT) s and look for: $(EXPECT)"
	@echo "make clean              Remove build/"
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
	$(RUN) west build -p auto -b $(BOARD) -d $(BUILD) $(APP)

run-qemu:
	$(RUN) west build -d $(BUILD) -t run

# QEMU does not exit by itself: timeout stops it, the log is kept in $(BUILD)/qemu.log
check-qemu:
	$(RUN) sh -c 'timeout $(QEMU_TIMEOUT) west build -d $(BUILD) -t run </dev/null >$(BUILD)/qemu.log 2>&1; \
	    cat $(BUILD)/qemu.log; \
	    if grep -qF "$(EXPECT)" $(BUILD)/qemu.log; then echo "CHECK PASS"; else echo "CHECK FAIL: no \"$(EXPECT)\""; exit 1; fi'

clean:
	rm -rf build
