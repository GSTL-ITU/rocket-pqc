# Development notes

Decisions, facts checked against upstream source, and pitfalls. Read this before changing
the setup. Facts carry the file they were checked in, so they can be checked again after
a version bump.

## Repository conventions

- Layout: `app/` (Zephyr app), `boards/` (board port), `hw/` (Chipyard + our configs),
  `lib/` (PQC library), `docker/` + `.devcontainer/`, `docs/`. See the README tree.
- Every tool runs in the Docker images; the Makefile wraps commands in `docker run`
  unless `ROCKET_PQC_CONTAINER` is set (it is, inside the images). Same pattern as
  HORNET-RV32IMF (`HORNET_CONTAINER`).
- Commit messages: short imperative subject, body explains why. The author is the
  developer; no tool-generated trailers or footers.
- The repository uses SHA-1 objects. Git cannot add a SHA-1 submodule to a SHA-256
  repository ("cannot add a submodule of a different hash algorithm"), and every
  upstream (Chipyard, Zephyr, our other repos) is SHA-1. Do not create GSTL-ITU
  repositories with the SHA-256 option.
- Work in small steps: plan first, agree, then create many files or start long builds.

## Zephyr side

- West "T2 star" topology: this repository is the manifest repository; `west.yml` pins
  `zephyr` to a release tag (never a branch) and imports only `mbedtls`,
  `tf-psa-crypto`, `picolibc` through `name-allowlist`.
- Zephyr v4.5.0 (Dec 2026, latest release). Its `SDK_VERSION` is 1.0.1. It ships Mbed TLS
  4.1.1 and TF-PSA-Crypto 1.1.1 as two projects (`doc/releases/release-notes-4.5.rst`).
  `tf-psa-crypto-drivers` is only used by TF-M boards (`boards/arm/fvp_corstone1000`), so it is
  left out.
- Minimum host versions of Zephyr 4.5: CMake 3.28 (`cmake/modules/zephyr_default.cmake`),
  Python 3.12 (`cmake/modules/python.cmake`). Ubuntu 24.04 has exactly these.
- To bump Zephyr: change `revision:` in `west.yml`, `make docker-build` (the image reads
  the version and the matching SDK version from it), `make ws`, rebuild, rerun the checks.
- `zephyr/module.yml` with `board_root: .` makes the build search `boards/` here.
- PMP: `CONFIG_RISCV_PMP=y`, `CONFIG_USERSPACE=y`, `CONFIG_PMP_SLOTS` must equal the
  hardware's nPMPs (8). `PMP_SLOTS` defaults to 8 (`arch/riscv/Kconfig`), but Zephyr's QEMU
  `virt` SoC sets 16 (`soc/qemu/virt_riscv/Kconfig.defconfig`), so on QEMU we set 8
  ourselves to have the same budget as on Rocket.
- PMP budget with userspace and 8 slots, measured in M1 (`arch/riscv/core/pmp.c`):
  `PMP_DATA_EXECUTION_PREVENTION` (default y with >= 8 slots) takes the last two (6: a
  no-access "user-mode blocker" over the whole address space, set only in U-mode; 7: locked
  RW over everything, i.e. no execute outside the ROM entry). `PMP_POWER_OF_TWO_ALIGNMENT`
  (default y with exactly 8 slots) makes every region one NAPOT slot, so partitions and
  stacks are padded to powers of two. Global: slot 0 = ROM (code + rodata, R-X, locked);
  +1 with `HW_STACK_PROTECTION` (off on qemu_riscv32). Per user thread: 1 stack slot, then
  the domain's partitions: at most 4 (`arch_mem_domain_max_partitions_get()`). Zephyr's
  own PMP dump is compiled out (`PMP_DEBUG_DUMP 0`); `app/src/pmp_dump.c` prints the map
  from the thread's U-mode copy (`struct _thread_arch`).
- In the fatal error handler the PMP CSRs already hold the kernel's entries (trap entry
  calls `z_riscv_pmp_kernelmode_enable`), but `mcause`/`mtval` are still those of the fault
  (Zephyr's `z_riscv_fatal_error` reads them the same way). When the handler returns for
  a user thread, Zephyr aborts only that thread.
- User threads in our own domains only call `printk` (a system call); anything that uses
  picolibc globals would also need `z_libc_partition` in the domain.
- `qemu_riscv32_defconfig` sets `STACK_SENTINEL=y`, which userspace does not allow;
  `prj.conf` turns it off to avoid the Kconfig warning.
- QEMU comes from the SDK host tools (what Zephyr tests with); Zephyr finds it through
  the SDK, `QEMU_BIN_PATH` overrides (`cmake/emu/qemu/binary.cmake`).
- Zephyr's own Python requirements: the image installs `requirements-base.txt` and
  `requirements-build-test.txt`; `requirements-run-test.txt` (pyocd, OpenCV, ...) is
  left out to keep the image small.
- ccache: Zephyr 4.5 ignores ccache older than 4.12 without an error
  (`cmake/modules/FindCcache.cmake`: "Found unsuitable version"); Ubuntu 24.04 has 4.9.1,
  so the image installs the static release binary (SHA-256 pinned in the Dockerfile).
  A build directory configured without ccache keeps `CCACHE-NOTFOUND` until `make clean`.
- SDK 1.0 layout: toolchain in `/opt/zephyr-sdk/gnu/riscv64-zephyr-elf/bin`, QEMU 10.0.2 in
  `/opt/zephyr-sdk/hosttools/sysroots/x86_64-pokysdk-linux/usr/bin` (there is also a
  Xilinx QEMU under `usr/xilinx/bin`; not ours). Neither is on `PATH`; Zephyr finds both.
- The SDK is 2.2 of the image's 4.0 GB: the RISC-V toolchain has all rv32/rv64
  multilibs. Pruning to rv32 (as HORNET's image does with its GCC) is possible later.
- The boot banner shows the Zephyr commit (`41d10b597304` for v4.5.0), not the tag:
  `make ws` fetches with `--depth=1` and no tags, so `git describe` finds none.

## Hardware side (Chipyard, Rocket)

- Chipyard is the submodule `hw/chipyard` = `GSTL-ITU/chipyard`, a fork of
  `ucb-bar/chipyard`, at 1.15.0 (`157dd69`). rocket-chip comes with Chipyard
  (`generators/rocket-chip`); it is not forked separately. Changes go on our fork.
- `.gitmodules` has `update = none` for `hw/chipyard`, so `git submodule update --init`
  and `clone --recursive` skip it; Chipyard's own `build-setup.sh` step 2 uses
  `init-submodules-no-riscv-tools.sh --full`, which also pulls FireSim and other large
  submodules. We call that script without `--full`.
- Chipyard's prerequisites are only conda (Miniforge) and git (`docs/Chipyard-Basics/Initial-Repo-Setup.rst`).
  JDK (`openjdk=20`), sbt, `verilator==5.022`, dtc and gcc 15 come from its conda lockfile
  (`conda-reqs/chipyard-base.yaml`, `conda-reqs/conda-lock-reqs/`); the RISC-V tools from
  `riscv-tools==1.0.10` (ucb-bar channel). Do not install a JDK, sbt or Verilator in the
  image: they would be other versions than the lockfile's.
- `build-setup.sh` steps: 1 conda env, 2 submodules, 3 toolchain collateral (Spike, PK,
  riscv-tests, libgloss, `libfesvr` which the Verilator harness links), 4 ctags, 5 Scala
  precompile, 6-9 FireSim/FireMarshal, 10 CIRCT (firtool), 11 cleanup. `--use-lean-conda`
  skips 4, 6-9. Step 3 writes into the conda env (`$CONDA_PREFIX/riscv-tools`), so the env
  lives in a writable named volume, not in the image.
- Chipyard keeps sbt's ivy and global directories in the checkout (`SBT_OPTS` in
  `variables.mk`: `$(base_dir)/.ivy2`, `$(base_dir)/.sbt`); coursier uses `~/.cache/coursier`
  (volume). `JAVA_HEAP_SIZE ?= 8G` (`variables.mk`): the full container needs 16 GB.
- Chipyard ships `dockerfiles/Dockerfile`, but it is a CI image (runs as UID 0, clones
  Chipyard inside, Docker Hub image marked deprecated in the docs); not usable as a dev
  container with a mounted workspace, hence our own.
- `TinyRocketConfig` (`generators/chipyard/src/main/scala/config/RocketConfigs.scala`) =
  `WithNoScratchpads` + `WithIncoherentBusTopology` + `WithNBanks(0)` + `WithNoMemPort` +
  `With1TinyCore` + `AbstractConfig`.
- `With1TinyCore` (rocket-chip `src/main/scala/rocket/Configs.scala`): RV32, `useVM = false`,
  no FPU, mul/div, no BTB, data scratchpad of 256 sets x 1 way x 64 B = 16 KiB at
  `0x8000_0000`, 64-set I-cache.
- `RocketCoreParams` (`src/main/scala/rocket/RocketCore.scala`): `useUser = false`,
  `nPMPs = 8` by default. Stock TinyRocket has no U-mode; our config sets `useUser = true`.
- Rocket's DTS `riscv,isa` (`tile/BaseTile.scala`, `isaDTS`) has no U letter; the DTS shows
  `riscv,pmpregions` and `riscv,pmpgranularity`. U-mode is visible in `misa`
  (`rocket/CSR.scala`, `isaString` adds "U" when `usingUser`), which the app prints.

## Docker

- One `docker/Dockerfile`, targets `zephyr` and `full` (= `zephyr` + Miniforge), Ubuntu
  24.04, linux/amd64. The build context is the repository root; `.dockerignore` admits
  only `west.yml`.
- User `ubuntu` (UID 1000, Ubuntu's default). Dev containers remap it to the host UID
  (`updateRemoteUserUID`); `make` runs `-u $(id -u):$(id -g)` with `HOME=/home/ubuntu`;
  the volume mount points are world-writable so another UID also works.
- Named volumes, shared by the Makefile and both dev containers: `rocket-pqc-west`
  (`/workspace`), `rocket-pqc-ccache`, and for full `rocket-pqc-conda-envs`,
  `rocket-pqc-conda-pkgs`, `rocket-pqc-coursier`.
- `--security-opt label=disable` everywhere: with SELinux enforcing in Docker (Fedora),
  bind mounts are otherwise refused. Docker ignores it when SELinux is off.

## PQC library

- `lib/common-pqc-lib-riscv` = `GSTL-ITU/common-pqc-lib-riscv`, branch `dev` (HORNET v2
  harnesses with known-answer digests; also what cva6-pqc's `pqc_bench` uses).
- Its RNG (`rng.c`/`randombytes.c`) is a deterministic test generator: fine for KATs,
  replaced by Zephyr's entropy/CSPRNG before TLS (M4).
- Where the Zephyr glue goes (module.yml, CMake, Kconfig): decided at M3, either in this
  repository or in the library repository.
