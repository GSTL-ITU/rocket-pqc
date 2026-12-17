# FreeRTOS vs Zephyr on the low-end core: status and lab handoff

> Update 2026-12-17 (lab PC): merged into `main`; the board runs of L2 and the memory
> comparison of L5 are now the configuration matrix of [EVALUATION.md](EVALUATION.md)
> (`make overnight`), with each configuration preloaded on its smallest core. The latency
> suite (L4) is still open. The sections below are the home PC's record.

State on 2026-12-17, branch `freertos`. Initial four-way results: see "Initial results" below. This file is the single record of the FreeRTOS work:
why it exists, what was done on the home PC, what it showed so far, and what to run next on
the lab PC (which has the Nexys Video and the `build/eval` results).

## Why

The project picks a software stack for two design points:

- **High-end:** BOOM or CVA6 with Linux. Not affected by this work.
- **Low-end:** TinyRocket (RV32IMAC) with an RTOS. Today that is Zephyr with userspace
  (PMP isolation, M1–M4a in `docs/ROADMAP.md`).

The isolation requirement for the low-end design is not defined yet. FreeRTOS cannot
isolate tasks: its upstream RISC-V port runs every task in M-mode and has no PMP or U-mode
support. If isolation is not required, though, it may be smaller and faster. The goal is to
measure both, mainly on latency and memory overhead, and pick the better one, or combine
the best parts of each.

What the bare-metal vs Zephyr evaluation already shows (dashboard "TinyRocket: bare metal
vs Zephyr on CW305/CW310", board numbers at 50 MHz):

- **Cycles hardly separate the options.** At `-Os`, Zephyr was 2–7 % slower than bare
  metal. The cause was not the scheduler. Userspace forces linking with `--no-relax`, and
  timeslice interrupts add more. With both matched, Zephyr and bare metal retire the same
  instructions (ML-DSA-44 sign: 25,476,149 each).
- **Memory decides.** The bare-metal images fit 128 KiB (33.5 BRAM36). Zephyr with
  userspace needs 325 KiB: 64 KiB stack, plus 52 KB of padding to meet PMP NAPOT alignment.
  That forces a 512 KiB scratchpad, or 129.5 BRAM36. The CW305-A100 (XC7A100T) has 135.
- **The core shrinks too.** The 128 KiB core without PMP or U-mode needs 3,825 LUTs and
  reaches 96.4 MHz. The 512 KiB core with U-mode and 8 PMPs needs 5,347 LUTs and reaches
  89.9 MHz (A100T-2, out-of-context runs).

So the comparison needs four software configurations, not two. Otherwise "which RTOS" and
"isolation or not" get mixed up:

1. Bare metal.
2. FreeRTOS.
3. Zephyr without userspace (still to build).
4. Zephyr with userspace (today's app).

## What the check on 2026-12-17 found

- **Git:** `main` = `origin/main` = `2f5df3d`, working tree clean. All code up to M4a and
  `EvalConfigs.scala` is committed.
- **The evaluation behind the dashboard is not in git.** It lived in `build/eval/`, which
  `.gitignore` excludes. That covers `make_data.py`, `sizes.py`, `ooc.tcl`, `status.py`,
  the bare-metal harness build, 15 UART logs, 36 Vivado OOC runs and `sizes.json`. The
  Zephyr variants "no timeslicing" and "kernel and libc built for speed" are not Kconfig
  options or Makefile targets in the repo either. The dashboard holds only the derived
  JSON, so these results cannot be rebuilt from the repository. **First job on the lab
  PC: step L1 below.**
- **Stray file:** `.Xil/Vivado-971646-fedora/.lpr` (Vivado scratch) was committed by
  mistake. Remove it and add `.Xil/` to `.gitignore`.
- **ROADMAP gap:** `docs/ROADMAP.md` does not record the bare-metal vs Zephyr results or
  the area/Fmax results yet.

## What was done (home PC)

### F1: environment, Zephyr baseline on QEMU

`make docker-build` built `rocket-pqc-zephyr:latest` (4.0 GB). `make ws` created the west
workspace. Only the `lib/common-pqc-lib-riscv` submodule is checked out; Chipyard is not
needed for this work.

`make check-qemu` gives `ISOLATION TEST: PASS` and `PQC KAT: PASS` (325 KB image). The
same run with the PQC library at `-Os` passes too.

### F2: FreeRTOS port, `PQC KAT: PASS` on QEMU

New files:

```
lib/FreeRTOS-Kernel/           submodule, FreeRTOS-Kernel V11.3.3 (MIT), shallow
freertos/
  CMakeLists.txt               the build; options below
  cmake/zephyr-sdk.cmake       toolchain: the Zephyr SDK's riscv64-zephyr-elf GCC 14.3
  link.ld.in                   one RAM region at 0x8000_0000, length FRTOS_RAM_KIB
  include/board.h              qemu_virt | nexys_video_tsi (mtime rate, console, exit)
  include/FreeRTOSConfig.h     kernel configuration (see the decisions below)
  include/console.h, pqc_kat.h
  pqc/bench_freertos.h         BENCH_PLATFORM header for the harnesses (mcycle/minstret)
  src/start.S                  reset: gp, sp, clear msip, mtvec, clear .bss, main
  src/main.c                   misa line, PQC task (static, 64 KiB stack), hooks
  src/console.c                NS16550 + SiFive test exit (QEMU); HTIF console + exit (TSI)
  src/pqc_kat.c                digest check: same logic as app/src/pqc_kat.c
Makefile                       freertos-build, check-qemu-freertos, check-fpga-tsi-freertos
```

The FreeRTOS image reuses Zephyr's PQC pieces unchanged: `app/pqc/pqc_sources.cmake`
(same sources and defines), `app/pqc/pqc_expected.h` (same known answers) and the same
output lines. `make_data.py` therefore parses FreeRTOS logs as it parses Zephyr's.

CMake options, passed as `FRTOS_ARGS="-D..."` to make:

| Option | Default | Meaning |
|---|---|---|
| `FRTOS_BOARD` (make variable) | `qemu_virt` | or `nexys_video_tsi` |
| `FRTOS_PQC_OPT` | `-O3` | = `CONFIG_APP_PQC_OPTIMIZATION` |
| `FRTOS_OPT` | `-Os` | kernel and app (Zephyr: `-Os`) |
| `FRTOS_RAM_KIB` | `512` | the link fails if the image does not fit |
| `FRTOS_PQC_STACK_KIB` | `64` | PQC task stack (Zephyr main stack: 64) |
| `FRTOS_PQC_MLDSA` | `ON` | = `CONFIG_APP_PQC_MLDSA` |
| `FRTOS_TIME_SLICING` | `ON` | `configUSE_TIME_SLICING` |
| `FRTOS_ASSERT` | `OFF` | `configASSERT` (Zephyr's `CONFIG_ASSERT` is off) |

### Decisions and why

- **Only the kernel may differ from the Zephyr build.**
  - Same compiler and C library: Zephyr SDK GCC 14.3 and picolibc.
  - Same code-generation flags, copied from Zephyr's `compile_commands.json`:
    `-march=rv32imac_zicsr_zifencei -mabi=ilp32 -mcmodel=medlow -std=c17
    -fno-strict-aliasing -fno-common -fno-reorder-functions -fno-defer-pop ...`.
    No `-ffreestanding`, because Zephyr does not use it and it changes code generation.
- **Integer-only printf** (`-DPICOLIBC_INTEGER_PRINTF_SCANF`): Zephyr's cbprintf has no
  floating point either. The default double-precision printf added about 7 KB.
- **Static allocation only, no heap** (`configSUPPORT_DYNAMIC_ALLOCATION 0`): every byte
  of RAM shows up in `size`, so footprints compare directly.
- **1 kHz tick:** the same as `CONFIG_SYS_CLOCK_TICKS_PER_SEC=1000` on the Nexys Video
  boards.
- **`configCPU_CLOCK_HZ` is the mtime rate**, not the core clock: 50 kHz on the Nexys
  Video, 10 MHz on QEMU. The port programs `mtimecmp` with `configCPU_CLOCK_HZ /
  configTICK_RATE_HZ` (`portable/GCC/RISC-V/port.c`, `uxTimerIncrementsForOneTick`).
  Setting 50 MHz there would make the tick 1000 times too slow.
- **QEMU runs with Zephyr's own options** for `qemu_riscv32`, including `-icount
  shift=6`. Without `-icount`, QEMU's `minstret` follows host time, and the first run
  showed 9 M "instructions" for keygen. With it, `minstret` counts instructions.
  `mcycle` on QEMU is never a cycle count.
- **The TSI console and exit copy `soc/gstl/tinyrocket_pqc/htif.c`.** `tohost` and
  `fromhost` sit in a loaded section (`.htif`), so `uart_tsi` writes them as zero.
  `start.S` clears `msip`, because the TSI boot ROM wakes the core with a software
  interrupt.
- **No power-of-two stacks:** FreeRTOS has no PMP regions, so the stack can be any size.
- **The Zephyr baseline is unchanged.** `freertos/src/pqc_kat.c` is a copy rather than a
  shared file. The only Zephyr-side changes are the opt-in switches for the
  no-userspace/no-PMP builds (next section), and the default build is checked identical.

### Bare metal and Zephyr without userspace: the other two configurations

So that all four configurations compare like for like, two more were built here:

- **Bare metal:** `-DFRTOS_NO_KERNEL=ON` builds the FreeRTOS tree without the kernel
  (`freertos/src/bare.c`). `main()` runs the same tests on a 64 KiB boot stack with
  interrupts off. Same compiler, flags, libc, console and digest check, and both schemes
  in one image.
- **Zephyr without userspace:** new app option `CONFIG_APP_ISOLATION_TEST` (default `y`,
  needs `USERSPACE`) and two overlays:
  - `app/conf/nouser.conf`: no userspace, no isolation test, PMP still on.
  - `app/conf/nopmp.conf`: the same with `CONFIG_RISCV_PMP=n`, for the core without PMP.
    Rocket boards only, because the QEMU SoC always has the PMP.

  Two small changes made `nopmp.conf` possible; neither changes the existing builds:
  - The SoC now has `imply RISCV_PMP` instead of `select`. Every board defconfig already
    sets `CONFIG_RISCV_PMP=y`.
  - `CONFIG_PMP_SLOTS=8` moved from `app/prj.conf` to `app/boards/qemu_riscv32.conf`.
    The Rocket SoC sets it itself.

  The default Zephyr build is checked unchanged: `make check-qemu` passes with 8 PMP
  slots, and the board image is still 332,800 B.

**Check of the method:** the bare-metal build at `-O3` on QEMU retires **exactly** the
instructions of the lab's bare-metal board run (HORNET harness build), operation by
operation: 1,424,731 / 1,589,055 (board 1,589,054) / 1,795,222 / 2,967,027 /
33,328,313 / 3,207,246. So these builds are the same code as the lab's, and with no
interrupts QEMU's `minstret` (with `-icount`) counts exact instructions.

## Initial results: bare metal vs FreeRTOS vs Zephyr vs Zephyr + U-mode (2026-12-17)

ML-KEM-768 and ML-DSA-44 in one image, all with `PQC KAT: PASS` (digests equal to the
native build). Same compiler (Zephyr SDK GCC 14.3), flags and picolibc throughout.

### Instructions per operation (QEMU, `minstret`, `-icount shift=6`)

Percentages are overhead over bare metal. QEMU counts instructions, not cycles, and runs
the tick on a virtual clock (FreeRTOS 1 kHz; Zephyr on `qemu_riscv32` 100 Hz, tickless).
Treat these as indications until the board runs (L2).

PQC library `-Os` (the fastest setting on the Rocket core):

| Operation | Bare metal | FreeRTOS | Zephyr, no userspace | Zephyr + U-mode |
|---|---:|---:|---:|---:|
| ML-KEM keygen | 1,210,992 | 1,221,522 (+0.9 %) | 1,234,836 (+2.0 %) | 1,258,742 (+3.9 %) |
| ML-KEM encaps | 1,370,565 | 1,382,580 (+0.9 %) | 1,390,501 (+1.5 %) | 1,421,780 (+3.7 %) |
| ML-KEM decaps | 1,600,479 | 1,614,384 (+0.9 %) | 1,619,455 (+1.2 %) | 1,658,920 (+3.7 %) |
| ML-DSA keygen | 2,277,026 | 2,296,871 (+0.9 %) | 2,323,808 (+2.1 %) | 2,358,788 (+3.6 %) |
| ML-DSA sign | 24,319,649 | 24,531,599 (+0.9 %) | 24,935,444 (+2.5 %) | 25,547,735 (+5.0 %) |
| ML-DSA verify | 2,461,383 | 2,482,848 (+0.9 %) | 2,500,411 (+1.6 %) | 2,541,679 (+3.3 %) |

PQC library `-O3` (as on HORNET and CVA6):

| Operation | Bare metal | FreeRTOS | Zephyr, no userspace | Zephyr + U-mode |
|---|---:|---:|---:|---:|
| ML-KEM keygen | 1,424,731 | 1,437,151 (+0.9 %) | 1,449,675 (+1.8 %) | 1,466,329 (+2.9 %) |
| ML-KEM encaps | 1,589,055 | 1,602,825 (+0.9 %) | 1,608,990 (+1.3 %) | 1,632,777 (+2.8 %) |
| ML-KEM decaps | 1,795,222 | 1,810,748 (+0.9 %) | 1,814,994 (+1.1 %) | 1,847,205 (+2.9 %) |
| ML-DSA keygen | 2,967,027 | 2,992,812 (+0.9 %) | 2,992,573 (+0.9 %) | 3,010,966 (+1.5 %) |
| ML-DSA sign | 33,328,313 | 33,618,833 (+0.9 %) | 33,569,822 (+0.7 %) | 34,095,991 (+2.3 %) |
| ML-DSA verify | 3,207,246 | 3,235,191 (+0.9 %) | 3,247,868 (+1.3 %) | 3,272,449 (+2.0 %) |

Reading:

- **FreeRTOS's overhead is a flat 0.9 % on every operation.** That fits a fixed cost per
  tick (1 kHz on QEMU's virtual clock, where 1 ms is about 15,600 instructions), not
  different PQC code. On the board, 1 ms is 50,000 cycles, so the share should be smaller.
  Board check: `-DFRTOS_TIME_SLICING=OFF` and the cycle counts.
- **Zephyr's overhead varies by operation**, which points to code rather than ticks (it
  ticks less here). The earlier board analysis names Zephyr's libc build (size-optimised
  `memcpy`/`memset`), and for userspace the `--no-relax` link. Userspace roughly doubles
  Zephyr's overhead.
- **Cycles still do not decide.** All four are within 5 % of bare metal.

### RAM (Nexys Video TSI board builds, PQC `-Os`, `_image_ram_end - 0x8000_0000`)

| Configuration | RAM used | 128 KiB core? | Core it needs |
|---|---:|---|---|
| Bare metal | 117,888 B | yes (89.9 %) | `tile-noPMP-128K` |
| FreeRTOS | 125,760 B | yes (95.9 %) | `tile-noPMP-128K` |
| Zephyr, no userspace, PMP on (`nouser.conf`) | 150,736 B | no: 22,160 B of it is PMP padding of the code region | `tile-noU-512K`¹ |
| **Zephyr, no userspace, no PMP (`nopmp.conf`)** | **127,952 B** | **yes (97.6 %)** | `tile-noPMP-128K` |
| Zephyr + U-mode (today's app, isolation test) | 332,800 B | no | `tile-U-512K` |

¹ or a 256 KiB core; the scratchpad must be a power of two.

At `-O3`, FreeRTOS takes 133,536 B and no longer fits 128 KiB. Bare metal takes 125,504 B.

What the kernels cost on top of bare metal, with the 64 KiB stack included in all:
FreeRTOS +7.9 KB, Zephyr without PMP +10.1 KB, Zephyr with userspace +215 KB. The
FreeRTOS kernel's own share from the linker map is about 2.0 KB of code and 3.4 KB of RAM
(2 KiB ISR stack, 1 KiB idle stack). PQC stack peak (`-Os`): bare 52,692 B, FreeRTOS
52,844 B, Zephyr 52,928 B. The harness sets it, not the kernel.

### What this means so far

- **Without an isolation requirement, all three non-isolated options fit the cheapest
  core** (`tile-noPMP-128K`: 3,825 LUTs, 33.5 BRAM36, 96.4 MHz on the A100T-2). They are
  within about 2 % in speed. FreeRTOS has the most margin: 5.3 KB free against Zephyr's
  3.1 KB, at 97.6 % full.
- Zephyr without PMP only just fits. A larger stack, more tasks, logging or the M5 TLS
  stack would push it out, so check it again before relying on it.
- **With isolation**, only Zephyr + U-mode provides it, at 512 KiB and the larger core.
  No new measurement changes that.
- The choice between FreeRTOS and Zephyr on the small core then rests on latency (L4,
  not measured yet), margin, and ecosystem: TLS for M5, drivers, and which code the team
  maintains.

## Continue on the lab PC

Commits in this repository are made by hand (`docs/DEVELOPMENT.md`). The `freertos`
branch was left uncommitted on the home PC: commit it there, push it, and pull it on the
lab PC.

### L0: get the branch

```sh
git fetch && git switch freertos
git submodule update --init lib/common-pqc-lib-riscv lib/FreeRTOS-Kernel
make check-qemu-freertos QEMU_TIMEOUT=60   # sanity: PQC KAT: PASS, CHECK PASS
```

### L1: commit the evaluation baseline (F0, before any new measurement)

From the lab PC's `build/eval/`, bring into the repository, for example under `eval/`
(small text files only):

- `make_data.py`, `sizes.py` (or `sizes.sh`), `ooc.tcl`, `status.py`, and the bare-metal
  harness build (Makefile or script).
- The 15 `*.board.log` UART logs. Each is a few KB; they are the raw evidence behind every
  cycle number.
- The Zephyr variants as Kconfig overlays, so `make build WEST_ARGS=-DEXTRA_CONF_FILE=...`
  reproduces them: `app/conf/noslice.conf` (no timeslicing) and `app/conf/speed.conf`
  (kernel and libc built for speed). Write down the exact Kconfig lines used.
- The Vivado OOC summaries: per run, `util.txt` and `timing.txt` (or a CSV made from
  them), not the checkpoints.
- Remove `.Xil/` from git and add it to `.gitignore`.
- Add an M-section to `docs/ROADMAP.md` with the bare-metal vs Zephyr tables.

Point `make_data.py`'s paths at the new folder so the dashboard can be regenerated.

### L2: all four on the board (F3), no Vivado run needed

The UART-TSI bitstream (`TinyRocketPQCNexysVideoTSIConfig`: 512 KiB, PMP, U-mode) loads
any ELF. Images without PMP or userspace run on it unchanged; their cycle counts match a
smaller core with the same pipeline. `check-fpga-tsi-freertos` does for the FreeRTOS ELF
what `check-fpga-tsi` does for Zephyr. Save each log under the `make_data.py` naming:

```sh
L=build/eval/logs
# FreeRTOS (default -O3) and its variants
make check-fpga-tsi-freertos                                        && cp build/freertos-nexys_video_tsi/uart.log $L/freertos-O3.board.log
make check-fpga-tsi-freertos FRTOS_ARGS="-DFRTOS_PQC_OPT=-Os"        && cp build/freertos-nexys_video_tsi/uart.log $L/freertos-Os.board.log
make check-fpga-tsi-freertos FRTOS_ARGS="-DFRTOS_PQC_OPT=-Os -DFRTOS_RAM_KIB=128" \
                                                                    && cp build/freertos-nexys_video_tsi/uart.log $L/freertos-Os-128K.board.log
make check-fpga-tsi-freertos FRTOS_ARGS="-DFRTOS_PQC_OPT=-Os -DFRTOS_TIME_SLICING=OFF" \
                                                                    && cp build/freertos-nexys_video_tsi/uart.log $L/freertos-Os-noslice.board.log
# bare metal from the same tree (cross-check against the HORNET bare-metal runs)
make check-fpga-tsi-freertos FRTOS_ARGS="-DFRTOS_NO_KERNEL=ON -DFRTOS_PQC_OPT=-Os" \
                                                                    && cp build/freertos-nexys_video_tsi/uart.log $L/bare-tree-Os.board.log
# Zephyr without userspace, with and without PMP (no isolation test: EXPECT changes)
make check-fpga-tsi EXPECT="PQC KAT: PASS" WEST_ARGS='-DEXTRA_CONF_FILE=conf/nouser.conf -DCONFIG_APP_PQC_OPTIMIZATION=\"-Os\"' \
                                                                    && cp build/tinyrocket_pqc_nexys_video_tsi/uart.log $L/zephyr-nouser-Os.board.log
make check-fpga-tsi EXPECT="PQC KAT: PASS" WEST_ARGS='-DEXTRA_CONF_FILE=conf/nopmp.conf -DCONFIG_APP_PQC_OPTIMIZATION=\"-Os\"' \
                                                                    && cp build/tinyrocket_pqc_nexys_video_tsi/uart.log $L/zephyr-nopmp-Os.board.log
```

`freertos-build` configures with `cmake --fresh`, so each run has exactly the options in
`FRTOS_ARGS`. `make build` (Zephyr) uses `west build -p auto`. If a Zephyr variant looks
like the previous one, delete `build/tinyrocket_pqc_nexys_video_tsi` between variants.

**Not yet run on hardware:**

- The FreeRTOS/bare HTIF path. QEMU tested everything else. If a run fails:
  - **No output, then a timeout after 300 s:** `nm freertos.elf | grep tohost` must show
    both `tohost` and `fromhost`.
  - **Output stops after the boot lines:** suspect the tick (`mtime` is 50 kHz; see
    `configCPU_CLOCK_HZ` above).
  - **`FATAL: ...` lines:** they come from `src/main.c` / `src/bare.c`.
- The Zephyr `nopmp.conf` image. It builds, but no QEMU target can run it.

Then add the logs to `RUNS` in `make_data.py` and fill in this table (board, PQC `-Os`;
the first three columns are your earlier runs):

| Operation | bare metal | Zephyr + U (default) | Zephyr + U (no slice, for speed) | FreeRTOS | Zephyr no U | Zephyr no PMP |
|---|---:|---:|---:|---:|---:|---:|
| ML-KEM keygen | 1,731,420 | 1,768,135 | 1,709,440 | ? | ? | ? |
| ML-KEM encaps | 2,016,097 | 2,064,220 | 2,026,785 | ? | ? | ? |
| ML-KEM decaps | 2,417,083 | 2,472,356 | 2,434,810 | ? | ? | ? |
| ML-DSA keygen | 3,153,278 | 3,366,336 | 3,193,192 | ? | ? | ? |
| ML-DSA sign | 40,025,957 | 41,560,707 | 39,756,253 | ? | ? | ? |
| ML-DSA verify | 3,439,260 | 3,660,078 | 3,473,909 | ? | ? | ? |

### L3: Zephyr without userspace: done on QEMU (see the results above)

What remains for it is the board runs in L2. If Zephyr stays a candidate for the 128 KiB
core, also try trimming it (logging, `CONFIG_ISR_STACK_SIZE`) to see how much margin it
can get back.

### L4: latency suite (F4, not written yet)

One source with a small adapter per OS. Targets: FreeRTOS, Zephyr without userspace,
Zephyr with userspace, and bare metal where it applies. Everything is timed with
`mcycle`, reporting min/median/max over at least 1,000 iterations, on the board:

- **Interrupt entry:** a CLINT software interrupt (write `msip`), from `mcycle` at the
  write to `mcycle` at the first ISR instruction. Do not time with `mtime`: at 50 kHz it
  has a resolution of 1,000 cycles.
- **Interrupt to task:** the ISR gives a semaphore and a waiting higher-priority task wakes
  (`xSemaphoreGiveFromISR` / `k_sem_give`).
- **Context switch:** two tasks pass a semaphore back and forth; also yield.
- **Jitter of a 1 ms periodic task:** wake-up `mcycle` minus the ideal time.
- **Zephyr with userspace only:** system-call overhead, which is the price of isolation.

QEMU can check that the code works; only the board gives numbers. The FreeRTOS
configuration already enables what this needs (counting semaphores, task notifications,
`vTaskDelayUntil`).

### L5: memory and decision (F5, F6)

- Run `sizes.py` on all four configurations: the full PQC image, a kernel-only image per
  OS, the cost per extra task (TCB plus minimum stack), and the stack high-water mark.
- The smallest scratchpad that fits sets the core (`tile-noPMP-128K` or `tile-noU-128K`
  vs `tile-U-512K`). Those already have Vivado OOC numbers, so new Vivado runs are only
  needed for a new core.
- Add FreeRTOS and Zephyr-without-userspace rows to the dashboard's cycles and footprint
  data, plus a new latency dataset. Then write the decision matrix: cycles, latency, RAM
  (giving BRAM and the board), isolation, TLS/ecosystem for M5, licence (FreeRTOS MIT,
  Zephyr Apache-2.0).

### Optional, only if isolation becomes a requirement (F7)

FreeRTOS on RISC-V has no upstream MPU/PMP support. The options:

- **A fixed, locked M-mode PMP set at boot:** code read/execute only, data never
  executable, guard regions. Cheap, but tasks are not isolated from each other.
- **A U-mode port of our own:** a large job that puts security-critical kernel code on us.

Zephyr with userspace already provides real isolation. So if isolation is required,
Zephyr stays on the low-end design.

## Home PC notes

12 cores, 15 GiB RAM: run make with `CPUS=4 MEMLIM=4g`. Docker images, `make ws`, QEMU and
the FreeRTOS/Zephyr app builds are fine there. Chipyard (`make hw-*`), Verilator and
Vivado belong on the lab PC.
