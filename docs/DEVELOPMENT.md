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
- Commits are made by the developers only, by hand; no tool-generated commits, trailers
  or footers. Commit messages: short imperative subject, body explains why.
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
- `make hw-setup` (`hw/setup.sh`) instead of Chipyard's `build-setup.sh` alone:
  - on Ubuntu 24.04 (glibc 2.39) `build-setup.sh` step 1 edits
    `conda-reqs/chipyard-base.yaml` (sysroot 2.34 -> 2.39) and re-solves the lockfiles,
    i.e. dirties the submodule and drops the pinned versions. `hw/setup.sh` installs the
    pinned lean lockfile with conda-lock itself into `/opt/conda/envs/chipyard` (volume,
    3.6 GB; 7.2 GB once step 3 has added the RISC-V tools), then runs
    `build-setup.sh -s 1 -s 2` (+ `HW_SETUP_ARGS`, e.g. `-s 3` to skip a finished step);
  - the env's `activate-riscv-tools.sh` reads unset variables, so `conda activate` fails
    under `set -u`; `hw/env.sh` turns `-u` off around it. The activation sets
    `RISCV=$CONDA_PREFIX/riscv-tools`.
- Our Scala lives in `hw/configs/src/main/scala` (package `rocketpqc`). Chipyard compiles
  it through a hook in our fork: `CHIPYARD_EXTRA_SCALA_DIRS` (colon-separated) is added
  to the `chipyard` sbt project (`build.sbt`) and to `CHIPYARD_SOURCE_DIRS` (`common.mk`, so
  make notices changes). `hw/env.sh` sets it; `make hw-*` pass `CONFIG_PACKAGE=rocketpqc`.
- TinyRocket's memory is the D-cache in scratchpad mode (rocket-chip
  `HellaCache.scala`): size = `nSets x blockBytes` (64 B), `nWays == 1`, `nMSHRs == 0`, so
  only powers of two. Our configs: `TinyRocketPQCConfig` (512 KiB) and
  `TinyRocketPQC1MiBConfig`; `WithPQCTinyCore(scratchpadKiB, nPMPs)` sets `useUser = true`.
- Chipyard simulation: the harness's TSI (serial TileLink, fesvr) writes the ELF into the
  scratchpad and wakes the core from the boot ROM's wait loop; it then jumps to
  `0x8000_0000`. UART: `sifive,uart0` at `0x1002_0000`, printed on the simulator's stdout.
  Simulations stop after `TIMEOUT_CYCLES` (default 10 M, a plain `=` in `variables.mk`, so
  only a command-line value overrides it); reaching it is a failure
  (`TestDriver.v`: `*** FAILED *** (timeout)`).
- Ending a run: fesvr polls the ELF symbol `tohost` over TSI and exits with code `n` when
  the target writes `(n << 1) | 1`. It ignores `tohost` unless `fromhost` exists too
  (riscv-isa-sim `fesvr/htif.cc`). Our SoC implements `sys_poweroff()` that way
  (`soc/gstl/tinyrocket_pqc/htif.c`, after waiting for the UART FIFO to drain); the app
  calls it after the test when `CONFIG_POWEROFF` is set.
- UART speed in simulation: Chipyard's 115200 baud with 2 stop bits costs ~48k pbus cycles
  per character; the first Verilator run managed ~190 characters in 11 minutes. Our
  configs add `WithUARTInitBaudRate(3125000)` (500 MHz / 160): it changes only the UART's
  reset divisor and the harness's `UARTAdapter` (divisor 32 at the 100 MHz harness clock).
  Zephyr writes the divisor itself from `current-speed`, which must match.
- Zephyr port (`soc/gstl/tinyrocket_pqc`, `boards/gstl/tinyrocket_pqc`, see
  `boards/README.md`): Zephyr's `riscv` CPU binding rejects `riscv,pmpregions`, so the
  count goes to `CONFIG_PMP_SLOTS` in the SoC; the SiFive UART driver needs
  `CONFIG_UART_SIFIVE_PORT_0=y` and a `pinctrl_soc.h` (a stub here). The machine timer runs
  at `timebase-frequency` (500 kHz), which Zephyr reads from `cpu@0`.
- Resource limits (the machine is shared): containers `--cpus=8`, 6 GB (zephyr) / 12 GB
  (full), `HW_JOBS=8`, Chipyard JVM heap 6G (`HW_JAVA_HEAP`; Chipyard's default is 8G).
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

## FPGA (Digilent Nexys Video)

- Chipyard's FPGA flow: `hw/chipyard/fpga`, `SUB_PROJECT=nexysvideo` (`fpga/Makefile`):
  sbt project `chipyard_fpga`, top `NexysVideoHarness`, part `xc7a200tsbg484-1`, board
  part `digilentinc.com:nexys_video:part0:1.1`; the Vivado scripts come from fpga-shells
  (`fpga/fpga-shells/xilinx/common/tcl`: synth, opt, place, route, bitstream, reports in
  `generated-src/<long name>/obj/report`). Our FPGA configs are in
  `hw/configs/fpga/src/main/scala` (package `rocketpqc.fpga`), compiled into
  `chipyard_fpga` through `CHIPYARD_FPGA_EXTRA_SCALA_DIRS` (fork hook, as
  `CHIPYARD_EXTRA_SCALA_DIRS`; `hw/env.sh` sets both).
- Vivado is the host's installation (`XILINX_DIR`, default `/xilinx/2025.2`), mounted
  read-only into the `full` container (`make fpga-*`). In batch mode it still needs
  libX11, libpixman, libpng16, libunwind, libelf and an en_US.UTF-8 locale (found with
  `ldd` on `Vivado/lib/lnx64.o`); the image has them. The Nexys Video board files are not
  in Vivado: the image has Digilent's `vivado-boards` (MIT, commit and SHA-256 pinned in
  the Dockerfile) and points `board.repoPaths` at them in `~/.Xilinx/Vivado/Vivado_init.tcl`.
- Vivado 2025.2 crashed (SIGSEGV, make Error 139) right after `route_design` in the
  container: its WebTalk/licence host-ID code (`libXil_lmgr11.so`) `dlopen`s
  `libudev.so.1` and crashes in `realloc` while enumerating devices. `hw/fpga/udev-stub`
  is an empty libudev (no devices); the Makefile builds it and puts it first on
  `LD_LIBRARY_PATH`. `LD_PRELOAD` of the same stub does not work (Vivado looks symbols
  up with `dlsym` on its own handle and aborts).
- `make` in a pipe or subshell: check Vivado's log, not only the exit code of the outer
  shell (`make fpga-bitstream` tees to `build/fpga-<config>.log`).
- JTAG: the board's FT2232 shows up as two hardware targets in Vivado's hardware server
  (serial `...A71F` and `...A71FB`); only one has the `xc7a200t`. At the default JTAG
  frequency Vivado sees no device; 1-3 MHz works. `hw/fpga/program.tcl` tries every
  target with `PARAM.FREQUENCY` = `FPGA_JTAG_HZ` (3 MHz). Programming runs with the host's
  Vivado (USB access), not in the container.
- The board has one USB-UART (FT232R, `/dev/serial/by-id/usb-FTDI_FT232R_USB_UART_*`).
  Chipyard's stock Nexys Video configs (`WithTinyNexysVideoTweaks`) use it for UART-TSI
  (the host's `uart_tsi` loads the program and proxies HTIF) and have no SiFive UART
  (`WithNoUART`). We use it as Zephyr's console instead: `WithNexysVideoUART` (harness binder,
  `hw/configs/fpga`) connects the SiFive UART to `NexysVideoHarness.io_uart_bb`. Harness
  binders are combined with `orElse`, so the one further left in the config wins.
- Without TSI there is no loader. `WithResetVector(0x80000000)` sets the boot ROM's
  `hang` address (= the reset vector, `BootROMLocated`), so the core starts in the
  scratchpad, and `hw/fpga/spad_init.py` writes `zephyr.elf` into the scratchpad BRAMs'
  initial contents after elaboration (`make fpga-bitstream`: verilog, spad_init,
  bitstream). The program is in the bitstream; a new image needs a new bitstream
  (~4 min, synthesis included).
- Scratchpad layout (rocket-chip `DCache.scala`, Chipyard's MacroCompiler): the data
  array is 2 SRAMs (`rockettile_dcache_data_arrays_{0,1}`, 32 bits wide, one per half of
  the 64-bit row); MacroCompiler splits each into 4 byte lanes, all instances of one
  module (`split_rockettile_dcache_data_arrays_0_ext`). Byte `b` of row `r`
  (`r = (addr - 0x8000_0000) >> 3`) is in array `b / 4`, lane `b % 4`. `spad_init.py`
  makes a copy of the lane module per lane with `initial $readmemh`, and points the
  wrappers at them. It is checked in Verilator with `TinyRocketPQCPreloadConfig`
  (same preload, `BINARY=none`).
- 1 MiB scratchpad (128K rows per lane): with cascaded RAMB36 pairs Vivado 2025.2 fails
  `place_design` with DRC REQP-1962 (the halves of a cascade get different `ADDR15`
  nets). `spad_init.py` sets `cascade_height = 1` on lanes deeper than 64K rows.
- Clocks: the FPGA configs run every bus at 50 MHz (PLL from the board's 100 MHz) and
  `mtime` at 50 kHz (`dts` of the generated sources). Zephyr's tick is set to 1 kHz on
  the board (`CONFIG_SYS_CLOCK_TICKS_PER_SEC`).
- Timing at 50 MHz (Vivado 2025.2, default strategies): WNS 1.0 ns for
  `TinyRocketPQCNexysVideoConfig`. The critical path is in the core (frontend `s2_pc` to
  the decode/kill logic, 13 LUT levels, 80 % routing). In the stock
  `TinyRocketNexysVideoConfig` it is the UART-TSI bridge's address arithmetic (WNS 0.8 ns).
- HTIF console (`CONFIG_TINYROCKET_PQC_HTIF_CONSOLE`, `soc/gstl/tinyrocket_pqc/htif.c`),
  for hardware without a SiFive UART (the UART-TSI variant): fesvr's syscall proxy
  (device 0, command 0) takes the address of a 64-byte aligned `magic_mem` with
  `{SYS_write = 64, fd, buf, len, ...}` in 64-bit words, runs it on the host and answers
  through `fromhost`. On RV32 the low word of `tohost` is written in one store (the high
  word stays 0), so fesvr never sees half a command.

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
- Its RNG (`randombytes.c`, one per scheme) is a deterministic test generator: fine for
  KATs, replaced by Zephyr's entropy/CSPRNG before TLS (M5). ML-KEM's is SHAKE256 over a
  fixed seed, ML-DSA's a xorshift32; both start from the same state on every run.
- The Zephyr glue is in this repository (decided at M4), not in the library, which
  stays bare-metal and unchanged: `app/pqc/pqc_sources.cmake` lists the harness sources
  (as the harness Makefiles do), `app/CMakeLists.txt` builds one static library per
  scheme with Zephyr's flags (`zephyr_interface`), `app/pqc/bench_zephyr.h` is the
  harnesses' platform header (`BENCH_PLATFORM` hook of `hornet/bench.h`, as cva6-pqc
  uses it), `app/src/pqc_kat.c` runs them.
- Linking two schemes into one image: all their functions are namespaced
  (`pqcrystals_kyber768_ref_*`, `pqcrystals_dilithium2_ref_*`, also their FIPS 202
  copies) except `randombytes`, and each harness has a `main`. Both are renamed per
  scheme on the command line (`-Drandombytes=pqc_<scheme>_randombytes`,
  `-Dmain=pqc_<scheme>_main`), so each scheme keeps its own RNG state, as in its native
  run. Found with `nm` on both libraries.
- `zephyr_library_named()` in the application's CMakeLists compiled the libraries but
  did not link them (undefined `pqc_*_main`); a plain `add_library` linked to
  `zephyr_interface`, then to `app`, works.
- Optimization: `zephyr_interface` puts Zephyr's `-Os` on every command line after the
  target's own options, so `target_compile_options(-O3)` loses. Source-file
  `COMPILE_OPTIONS` come after it: `CONFIG_APP_PQC_OPTIMIZATION` (default `-O3`, as on
  HORNET and CVA6) is set that way. Check with `compile_commands.json`.
- Known answers: `make pqc-native` builds the same sources with the image's gcc (no
  HORNET checkout needed, unlike the library's `make host`), runs them and writes the
  digest lines into `app/pqc/pqc_expected.h`. On the target, `pqc_printf` (the harnesses'
  `printf`) checks every digest line against that table. A changed expected digest
  gives `PQC KAT: FAIL (0 harnesses, 1 digests differ, 0 missing)` (negative control,
  checked once).
- Stack: ML-DSA-44 signing peaks at 52992 bytes of main's stack (measured with
  `CONFIG_INIT_STACKS`; the app prints it). `CONFIG_MAIN_STACK_SIZE` is 64 KiB: with
  `PMP_POWER_OF_TWO_ALIGNMENT` a stack of 96 KiB became a 128 KiB region aligned to
  128 KiB, and the image no longer fit in 512 KiB.
- The code is now larger than 64 KiB, so the global ROM PMP region is 128 KiB and the
  isolation test's key moved to `0x80020840` (the PMP map follows automatically).
- Cycle counts on QEMU are not cycles (QEMU's `mcycle` follows host time); `instret` is
  meaningful there and matches the Rocket's to within 0.2 % (timer interrupts during an
  operation count too, and the tick rates differ).
