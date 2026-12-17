# Roadmap

Each milestone ends with a run whose UART output is given below. Lines in `<...>`
change from run to run; lines starting with `E:` come from Zephyr's fatal error
handler and may differ in detail between Zephyr versions.

## M0: Docker image, Zephyr on QEMU

- `make docker-build` builds `rocket-pqc-zephyr:latest`.
- `make tool-versions` prints west, CMake, Ninja, dtc, `riscv64-zephyr-elf-gcc`, `qemu-system-riscv32`.
- `make ws` creates the west workspace (Zephyr v4.5.0, mbedtls, tf-psa-crypto, picolibc).
- `make build` (`west build -b qemu_riscv32 app`) and `make check-qemu` pass.

Expected UART output (`make check-qemu`, `build/qemu_riscv32/qemu.log`), as measured:

```
*** Booting Zephyr OS build 41d10b597304 ***
rocket-pqc: hello from qemu_riscv32
rocket-pqc: misa 0x4010112d (rv32acdfimu), U-mode yes
CHECK PASS
```

`41d10b597304` is the commit of the `v4.5.0` tag: `make ws` fetches without history or
tags, so the banner shows the commit instead of the tag. QEMU's `virt` CPU also has F and
D; the Rocket core's `misa` will differ (M2). Status: ✅ done (image 4.0 GB unpacked,
0.9 GB compressed; west workspace 0.7 GB; app 28.8 KB RAM).

## M1: user-mode isolation on QEMU

Two user threads (`K_USER`) in separate memory domains (`k_mem_domain`):

- `key_thread`, in the key domain, reads the key and prints a digest of it;
- `spy_thread`, in another domain, reads the same address and must be stopped by a
  PMP load access fault (`mcause` 5).

The app's fatal error handler (`app/src/isolation.c`) turns the expected fault into the
verdict and prints the spy's PMP map (`app/src/pmp_dump.c`). The PMP budget is the
Rocket's: `CONFIG_PMP_SLOTS=8` (Zephyr's QEMU board default is 16).

`make check-qemu` (default `EXPECT="ISOLATION TEST: PASS"`), measured output; the
register dump of the `E:` block is shortened:

```
*** Booting Zephyr OS build 41d10b597304 ***
rocket-pqc: hello from qemu_riscv32
rocket-pqc: misa 0x4010112d (rv32acdfimu), U-mode yes
isolation: PMP slots 8, at most 4 partitions per domain
isolation: key at 0x80010840, key partition 0x80010840+0x40, spy partition 0x80010880+0x8
key_thread (user, key domain): key digest 0x4e8b8348
spy_thread (user, other domain): reading key at 0x80010840
E:  mcause: 5, Load access fault
E:   mtval: 80010840
E:    mepc: 80000c6c
E: mstatus: 00000080
E: >>> ZEPHYR FATAL ERROR 0: CPU exception on CPU 0
E: Current thread: 0x80010a88 (spy_thread)
PMP, U-mode view of spy_thread (8 slots):
  pmp0  NAPOT R-XL 0x80000000-0x8000ffff global
  pmp1  NAPOT RW-- 0x80012000-0x800123ff thread stack
  pmp2  NAPOT RW-- 0x80010880-0x80010887 memory domain partition
  pmp3  OFF   ----                         unused
  pmp4  OFF   ----                         unused
  pmp5  OFF   ----                         unused
  pmp6  NAPOT ---- whole address space     user-mode blocker (only while in U-mode)
  pmp7  NAPOT RW-L whole address space     no execute anywhere else (locked)
isolation: spy_thread stopped by load access fault at 0x80010840
ISOLATION TEST: PASS
CHECK PASS
```

`mstatus.MPP = 0`: the fault came from U-mode. The key partition (`0x80010840+0x40`) has
no slot in the spy's map, so its read falls through to the blocker in `pmp6`.

The verdict requires all of: `key_thread` computed the right digest (it may read the key),
`spy_thread` did not get past the read, it faulted with `mcause` 5 and `mtval` = the key's
address, and no other user thread faulted. Otherwise it prints
`ISOLATION TEST: FAIL (<reason>)`. Negative control (checked once, not in the tree): with
`key_part` added to the spy's domain the spy reads `0x4b434f52` and the run ends in
`ISOLATION TEST: FAIL (spy read the key: 0x4b434f52)`, `CHECK FAIL`.

Status: ✅ done on QEMU. Image: 57.7 KB code (in a 64 KiB NAPOT ROM region), 78 KiB in
total (`_image_ram_end` = `0x80013800`).

## M2: TinyRocket variant, board port, M1 in RTL simulation

Hardware (`hw/configs`, built with Chipyard in the `full` image):

- Config = `TinyRocketConfig` with `useUser = true`, `nPMPs = 8`, a data scratchpad large
  enough for Zephyr with user mode and the PQC code (16 KiB in the stock config). The M1
  image needs 78 KiB, so 128 KiB is the minimum; PQC (M4) and TLS (M5) need more. Sizes
  are powers of two (Zephyr's NAPOT regions, the scratchpad's sets).
- Elaborates and builds a Verilator simulator in the `full` image (`make hw-setup`, `make hw-sim`).
- Generated DTS: `riscv,pmpregions = <0x8>` and the new scratchpad size. Rocket's
  `riscv,isa` string has no U letter (rocket-chip `BaseTile.isaDTS`); U-mode is checked
  in `misa` (bit 20), which the app prints.

Zephyr SoC and board `tinyrocket_pqc` (`soc/gstl/`, `boards/gstl/`, see
`boards/README.md`) from the generated DTS; `CONFIG_PMP_SLOTS=8`. Rerun M0 and M1 in the
RTL simulation: `make check-hw` (builds the app, runs the Verilator simulator; the app
ends the run through HTIF `tohost`, exit code 0).

Measured output (`build/tinyrocket_pqc/sim.log`), the `E:` register dump shortened as in M1:

```
*** Booting Zephyr OS build 41d10b597304 ***
rocket-pqc: hello from tinyrocket_pqc
rocket-pqc: misa 0x40901105 (rv32acimux), U-mode yes
isolation: PMP slots 8, at most 4 partitions per domain
isolation: key at 0x80010840, key partition 0x80010840+0x40, spy partition 0x80010880+0x8
key_thread (user, key domain): key digest 0x4e8b8348
spy_thread (user, other domain): reading key at 0x80010840
E:  mcause: 5, Load access fault
E:   mtval: 80010840
E:    mepc: 80000c6c
E: mstatus: 00000080
E: >>> ZEPHYR FATAL ERROR 0: CPU exception on CPU 0
E: Current thread: 0x80010a88 (spy_thread)
PMP, U-mode view of spy_thread (8 slots):
  pmp0  NAPOT R-XL 0x80000000-0x8000ffff global
  pmp1  NAPOT RW-- 0x80012000-0x800123ff thread stack
  pmp2  NAPOT RW-- 0x80010880-0x80010887 memory domain partition
  pmp3  OFF   ----                         unused
  pmp4  OFF   ----                         unused
  pmp5  OFF   ----                         unused
  pmp6  NAPOT ---- whole address space     user-mode blocker (only while in U-mode)
  pmp7  NAPOT RW-L whole address space     no execute anywhere else (locked)
isolation: spy_thread stopped by load access fault at 0x80010840
ISOLATION TEST: PASS
CHECK PASS
```

`misa` = RV32 + A, C, I, M, U, X (Rocket's custom-extension bit). The key, the partitions,
the fault address and the PMP map are the same as on QEMU: the image is the same apart
from the board's drivers. Rocket implements `pmpaddr` bits 29:0 only, so Zephyr's
all-ones "whole address space" reads back as `0x3fffffff` (still at least 4 GiB).

Status: ✅ done in RTL simulation (`TinyRocketPQCConfig`, 512 KiB scratchpad, 78 KiB used).
Times on the development machine: elaboration + Verilator build ~1 min after the first
one; `make check-hw` 5.6 min, most of it the TSI load of the ELF and the UART
(3.125 Mbaud in simulation, see DEVELOPMENT.md). Not yet measured: the area cost of
U-mode and PMP (needs synthesis, M3) and `TinyRocketPQC1MiBConfig` in simulation.

## M3: FPGA (Digilent Nexys Video)

The M2 hardware on the Nexys Video (XC7A200T-1), with Zephyr's console on the board's
USB-UART and the M1 run on the board. Vivado 2025.2 (host installation) runs in the
`full` image.

- Synthesis and implementation of Chipyard's stock `TinyRocketNexysVideoConfig` and of
  ours: what U-mode and the scratchpad cost (LUT, FF, BRAM, timing at 50 MHz).
- No UART-TSI: the board has one USB-UART, and it is Zephyr's console. The program is in
  the bitstream (`hw/fpga/spad_init.py` initialises the scratchpad BRAMs from
  `zephyr.elf`) and the core starts at `0x8000_0000`.
- `make check-fpga`: program over JTAG, read the USB-UART, expect `ISOLATION TEST: PASS`.

Measured output (`make check-fpga`, `build/tinyrocket_pqc_nexys_video/uart.log`), the
`E:` register dump shortened as in M1:

```
*** Booting Zephyr OS build 41d10b597304 ***
rocket-pqc: hello from tinyrocket_pqc_nexys_video
rocket-pqc: misa 0x40901105 (rv32acimux), U-mode yes
isolation: PMP slots 8, at most 4 partitions per domain
isolation: key at 0x80010840, key partition 0x80010840+0x40, spy partition 0x80010880+0x8
key_thread (user, key domain): key digest 0x4e8b8348
spy_thread (user, other domain): reading key at 0x80010840
E:  mcause: 5, Load access fault
E:   mtval: 80010840
E:    mepc: 80000c6c
E: mstatus: 00000080
E: >>> ZEPHYR FATAL ERROR 0: CPU exception on CPU 0
E: Current thread: 0x80010a78 (spy_thread)
PMP, U-mode view of spy_thread (8 slots):
  pmp0  NAPOT R-XL 0x80000000-0x8000ffff global
  pmp1  NAPOT RW-- 0x80012000-0x800123ff thread stack
  pmp2  NAPOT RW-- 0x80010880-0x80010887 memory domain partition
  pmp3  OFF   ----                         unused
  pmp4  OFF   ----                         unused
  pmp5  OFF   ----                         unused
  pmp6  NAPOT ---- whole address space     user-mode blocker (only while in U-mode)
  pmp7  NAPOT RW-L whole address space     no execute anywhere else (locked)
isolation: spy_thread stopped by load access fault at 0x80010840
ISOLATION TEST: PASS
CHECK PASS
```

The same run as in simulation; only the board's name and the thread object's address
(`0x80010a78`, no `poweroff` code in this image) differ.

Cost (`python3 hw/fpga/cost_table.py <configs>`, Vivado 2025.2 post-route reports,
XC7A200T: 133800 LUTs, 267600 FFs, 365 RAMB36, 740 DSPs). Stock = Chipyard's
`TinyRocketNexysVideoConfig` (16 KiB scratchpad, UART-TSI bridge, no SiFive UART);
"no U" = ours with `useUser = false`:

| | stock | ours, no U, 512 KiB | ours, 512 KiB | ours, 1 MiB |
|---|---|---|---|---|
| design: LUT / FF | 8978 / 3822 | 8440 / 3683 | 8399 / 3694 | 8623 / 3698 |
| design: RAMB36 / RAMB18 / DSP | 0 / 11 / 4 | 128 / 3 / 4 | 128 / 3 / 4 | 256 / 3 / 4 |
| Rocket core: LUT / FF | 2615 / 1273 | 2625 / 1273 | 2579 / 1284 | 2579 / 1284 |
| of which CSR file: LUT / FF | 1480 / 669 | 1476 / 669 | 1437 / 680 | 1437 / 680 |
| of which I-side PMP checker: LUT | 96 | 96 | 72 | 72 |
| D-cache / scratchpad: LUT / FF | 603 / 298 | 856 / 308 | 794 / 308 | 1021 / 314 |
| UART-TSI bridge: LUT / FF | 705 / 233 | - | - | - |
| WNS at 50 MHz | 0.787 ns | 1.948 ns | 1.007 ns | 2.571 ns |

- U-mode costs 11 flip-flops in the CSR file (the extra privilege state); the LUT counts
  move by a few tens either way between runs, which is placement noise, not logic.
  The 8 PMPs are in all three (rocket-chip's default `nPMPs = 8`).
- The 512 KiB scratchpad is 128 RAMB36 (35 % of the device), against 8 RAMB18 for 16 KiB;
  1 MiB is 256 RAMB36 (70 %) and ~230 LUTs of read multiplexers (no BRAM cascades there,
  see DEVELOPMENT.md). Both pass `make check-fpga`.
- Our design is smaller than the stock one: no UART-TSI bridge (705 LUT), but a SiFive
  UART on the USB-UART instead.
- Timing is met at 50 MHz in all four. Our critical path is in the core (frontend
  `s2_pc` to the decode/kill logic, 13 LUT levels, 80 % routing); the stock one's is in
  the UART-TSI bridge.

Status: ✅ done on the board (`make check-fpga`, 40 s including JTAG programming).
`make fpga-bitstream` takes ~4 min on the development machine (8 threads).
Alternative, also passing on the board: `make check-fpga-tsi` (46 s), Chipyard's
UART-TSI setup, where the host's `uart_tsi` loads the ELF over the USB-UART and Zephyr
prints through HTIF (`boards/README.md`); no bitstream rebuild for a new image.

## M4: PQC library under Zephyr

`lib/common-pqc-lib-riscv` (ML-KEM-768, ML-DSA-44) built into the Zephyr app, first on
QEMU, then in RTL simulation and on the Nexys Video (M3). The app runs the library's
HORNET harnesses after the isolation test; each times KeyGen, Encaps/Sign and
Decaps/Verify with `mcycle`/`minstret` and prints a digest of every output. The
digests must equal those of the native build of the same harness (as on HORNET and
CVA6): `make pqc-native` writes them into `app/pqc/pqc_expected.h`, and the app checks
every digest line against it. `EXPECT` now requires both verdicts.

### M4a: known-answer tests

Measured output on the board (`make check-fpga-tsi`, `-O3`), after the isolation test's
lines:

```
ISOLATION TEST: PASS
Kyber768 runs=1
clk_hz 50000000
cycles keygen 0 2703791 1464553
cycles encaps 0 3006870 1630986
cycles decaps 0 3365348 1844541
digest pk 0 9fcaffa89b6396d2
digest sk 0 c68fa259cba4aeca
digest ct 0 167357015db6e85e
digest ss 0 40427bdaada85c0a
digest ss_bad 0 050dffdcfdfda1a4
pk 1184 sk 2400 ct 1088 bytes
result PASS
Dilithium2 runs=1
clk_hz 50000000
cycles keygen 0 5430181 3006526
cycles sign 0 56965278 34048882
cycles verify 0 5817212 3267136
digest pk 0 dc7c02977e60e0fb
digest sk 0 58e4e32da2183544
digest sm 0 aa3a51697845bf26
pk 1312 sk 2560 sig 2420 bytes
result PASS
PQC KAT: PASS (ML-KEM-768, ML-DSA-44)
rocket-pqc: main stack 52992 of 65536 bytes used
```

`cycles <op> <run> <cycles> <instret>`. The digests are those of the native build, on
QEMU, in RTL simulation and on the board. Image: 325 KiB (`_image_ram_end` =
`0x80051400`), of which 64 KiB is main's stack.

Cycles on the board (50 MHz, seed 0, one run), by the PQC library's optimization flag
(`CONFIG_APP_PQC_OPTIMIZATION`; the rest of Zephyr stays `-Os`), and HORNET's from the
library's README (`-O3`):

| Scheme | Operation | Rocket `-O3` | Rocket `-O2` | Rocket `-Os` | HORNET `-O3` |
| :--- | :--- | ---: | ---: | ---: | ---: |
| ML-KEM-768 | KeyGen | 2,703,791 | 2,781,617 | 1,768,135 | 1,451,663 |
|  | Encaps | 3,006,870 | 3,090,386 | 2,063,981 | 1,645,824 |
|  | Decaps | 3,365,348 | 3,452,255 | 2,472,448 | 1,903,942 |
| ML-DSA-44 | KeyGen | 5,430,181 | 5,662,992 | 3,365,481 | 2,912,728 |
|  | Sign | 56,965,278 | 58,444,340 | 41,560,264 | 36,103,952 |
|  | Verify | 5,817,212 | 6,042,655 | 3,659,870 | 3,222,682 |

- At `-O3` the Rocket retires about as many instructions as HORNET needs cycles
  (within 1-6 %), at 1.7-1.85 cycles per instruction.
- `-Os` is 26-38 % faster on this core: it executes 14-25 % fewer instructions at
  1.4-1.6 cycles per instruction. `-O2` behaves like `-O3`. Why is not analysed
  yet (candidates: the 4 KiB I-cache, which fetches from the scratchpad over TileLink,
  and TinyRocket having no BTB). The default stays `-O3` to compare with HORNET and CVA6.
- RTL simulation: the same cycle counts as the board to within 1 % (ML-KEM-768 keygen
  2,687,132). `make check-hw` with ML-DSA takes more than an hour in Verilator;
  `WEST_ARGS=-DCONFIG_APP_PQC_MLDSA=n` runs ML-KEM only.

Also with the image preloaded in the bitstream (`make check-fpga`, 3.9 min for
`make fpga-bitstream`): `PQC KAT: PASS`, cycle counts within 1 % of the UART-TSI run's
(other console, other interrupts during an operation; ML-DSA-44 sign 57,512,835).

Status: ✅ on QEMU and on the board (`check-fpga`, `check-fpga-tsi`); RTL simulation:
see above.

### M4b: the crypto in its own domain

The PQC harnesses run in a user thread (`K_USER`) in their own memory domain
(`CONFIG_APP_PQC_USER`, default with userspace; `app/src/pqc_user.c`): its partition
`pqc_part` holds the PQC libraries' globals (keys, state) and the digest check's state,
plus picolibc's partition; the stack is the thread's own (64 KiB). Every other user
thread faults on them, as the isolation test's spy does on its key. The harnesses read the
user-mode counters `cycle`/`instret` (`main()` sets `mcounteren`; Zephyr 4.5 does so only
on secondary harts).

Status: ✅ on QEMU and on the board (`make cfg CFG=zephyr-u`): `ISOLATION TEST: PASS`,
`PQC KAT: PASS`; 1.5 to 2.4 % more instructions than Zephyr in M-mode (board, Dec 17). Cycles and the
cost against bare metal, FreeRTOS and Zephyr without isolation: docs/EVALUATION.md.

## M5: TLS

TLS (Mbed TLS / TF-PSA-Crypto from the west workspace) using the PQC algorithms.

### M5a: TLS 1.3 in its own user-mode domain ✅

`app/conf/tls.conf`, `app/src/tls_test.c`: a TLS 1.3 client and server in one image,
records through memory (the core has no network interface), 1 KiB of data after the
handshake; X25519, ECDSA P-256 certificate from a test CA (`app/src/tls_certs.c`),
AES-128-GCM. Mbed TLS, its heap, both ends' contexts and the server's private key are in
the TLS thread's domain (`tls_part`); a spy thread in another domain must take a load
access fault at the key's address. `TLS TEST: PASS` on QEMU and on the board
(`make cfg CFG=zephyr-u-tls`, 512 KiB core). Numbers: docs/EVALUATION.md.

### M5b: post-quantum TLS ⬜

Checked in the west workspace (Mbed TLS 4.1.1, TF-PSA-Crypto 1.1.1): ML-DSA exists only as
an experimental PSA driver (not in X.509 or TLS), ML-KEM not at all, and TLS 1.3 has no KEM
key share. Next: an ML-KEM-768 (and X25519MLKEM768) key share in Mbed TLS's TLS 1.3 code
with the ML-KEM of `lib/common-pqc-lib-riscv`, then ML-DSA certificates.
