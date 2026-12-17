# Evaluation: bare metal vs FreeRTOS vs Zephyr vs Zephyr + U-mode (+ TLS)

Five software configurations on TinyRocket (RV32IMAC) on the Digilent Nexys Video
(XC7A200T), each on the smallest core it runs on, with its program preloaded in the
bitstream. Three numbers per configuration: time overhead of the PQC operations against
bare metal, RAM, and FPGA area. Results: `make results` → `build/results/results.md`;
data files for a dashboard: `hw/eval/dashboard_data.py` → `build/results/dash-*.json`.

## The configurations

| `CFG` | Software | Isolation | Core (`hw/configs/fpga`) |
|---|---|---|---|
| `bare` | the FreeRTOS tree without the kernel (`FRTOS_NO_KERNEL`): `main()` runs the tests | none | `TinyRocketPQCNoPMP128KNexysVideoConfig`: M only, no PMP, 128 KiB |
| `freertos` | FreeRTOS 11.3.3, the tests in one task, no time slicing | none: FreeRTOS's RISC-V port runs every task in M-mode | the same |
| `zephyr` | Zephyr 4.5.0 without userspace and without PMP (`app/conf/nopmp.conf`), tests in `main()` | none | the same |
| `zephyr-u` | Zephyr with userspace: isolation test (M1), then the tests in a user thread in their own memory domain (M4b, `src/pqc_user.c`) | PMP: keys and state of the PQC code only in their domain | `TinyRocketPQC256KNexysVideoConfig`: M+U, 8 PMPs, 256 KiB |
| `zephyr-u-tls` | `zephyr-u` + a TLS 1.3 handshake in its own user domain (`app/conf/tls.conf`, `src/tls_test.c`) | PMP: also the TLS stack, its heap and the server key | `TinyRocketPQCNexysVideoConfig`: M+U, 8 PMPs, 512 KiB |

Common to all: Zephyr SDK GCC 14.3 and picolibc, `-march=rv32imac`, kernel and app `-Os`,
PQC library `-Os` (`PQC_OPT`, the fastest on TinyRocket: ROADMAP M4a), no timeslicing
(it only adds timer interrupts while one thread does the work: ~3 % on ML-DSA-44 signing
in Zephyr), the same known-answer check of every PQC output. Core at 50 MHz, console on
the SiFive UART (USB-UART), the program in the scratchpad BRAMs from the bitstream
(`hw/fpga/spad_init.py`).

Each configuration is built "as small as it goes": the smallest power-of-two scratchpad
that holds its image, and only the core features it needs (no PMP, no U-mode without
isolation). The memory-saving steps that apply to the Zephyr userspace builds:

- `main()` has a 4 KiB stack when the PQC code runs in its own thread (64 KiB only where
  it runs in `main()`: `nouser.conf`, `nopmp.conf`).
- The user threads' stacks go first in `.noinit`, sorted by alignment
  (`app/stacks-first.ld`, `app/stacks-range.ld`, `CONFIG_NOINIT_SNIPPET_FIRST`). With the
  PMP's power-of-two regions the 64 KiB PQC stack must be 64 KiB aligned; behind the
  kernel's small stacks that left a ~60 KiB gap. Without this `zephyr-u-tls` needs the
  1 MiB core.
- The PQC thread's 64 KiB stack goes first in RAM, right after the code region, which the
  PMP already pads to a 64 KiB boundary (`app/pqc-stack.ld`): everything else packs behind
  it, and `zephyr-u` fits 256 KiB (228.5 KiB instead of 268.5).

**Code layout.** TinyRocket's I-cache is 4 KiB and direct-mapped (64 sets of 64 B), so
where the linker puts the PQC code decides which of its hot loops evict each other: on
its own that moved ML-DSA-44's cycles by up to 19 % between images with the same
instructions. The PQC code (identical in every build) is therefore linked at
0x8000_0100 in every image, sorted by function name (`app/pqc-text.ld`,
`freertos/link.ld.in`; `cfg-sw` fails if it is not there). The overheads below are what
the OS adds, not where the linker happened to put code.

## Running it

```sh
make overnight              # QEMU pass, then every configuration on the board, then the tables (~30 min)
make cfg CFG=freertos       # one configuration: image (cfg-sw), bitstream (cfg-bit), board run (cfg-run)
make cfg-run CFG=freertos   # only program the saved bitstream and capture the run again
make cfg-qemu CFG=zephyr-u  # its QEMU counterpart (instruction counts, verdicts)
make results                # build/results/results.{json,md}
python3 hw/eval/dashboard_data.py   # the dashboard's data files, build/results/dash-*.json
```

`build/cfg/<cfg>/` keeps everything of a configuration: `image.elf`, `size.txt`,
`bit/` (bitstream, Vivado's `utilization.txt` and `timing.txt`, `vivado.log`),
`uart.log`. A board run ends at the line `rocket-pqc: run end, exit <n>`, which every
configuration prints last (`hw/fpga/uart_capture.sh`); each run is checked for its
verdicts (`PQC KAT: PASS`, and `ISOLATION TEST: PASS`, `TLS TEST: PASS` where they apply).
One Vivado run at a time, 8 CPUs, 12 GB (the Makefile's resource limits).

## Metrics

- **Time overhead**: board cycles (`mcycle`, or `cycle` in a user thread) of each of the six
  operations (ML-KEM-768 keygen, encaps, decaps; ML-DSA-44 keygen, sign, verify), relative
  to bare metal; the summary is the six together, where ML-DSA-44 signing dominates.
- **RAM**: `_image_ram_end - 0x8000_0000`: everything the image occupies in the scratchpad,
  code, data, stacks, heap and PMP alignment padding included. The core's scratchpad is
  the next power of two.
- **Area**: Vivado 2025.2 post-route utilisation of the whole design (`NexysVideoHarness`):
  LUT, FF, BRAM36 (RAMB36 + RAMB18/2), DSP; WNS at 50 MHz.

## Results

Board run of Dec 17 (`make overnight`, 18:30 to 18:57). `build/results/results.md` has
these tables and the per-operation cycles; every run regenerates it.

| Configuration | Core | PQC time overhead (6 ops) | per op | RAM used | Scratchpad | LUT | FF | BRAM36 | DSP | WNS @ 50 MHz |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Bare metal | M only, no PMP | 0 | 0 | 115.1 KiB | 128 KiB | 7,159 (5.4 %) | 3,385 (1.3 %) | 33.5 (9.2 %) | 4 | 1.61 ns |
| FreeRTOS | M only, no PMP | +0.3 % | -0.1 .. +2.4 % | 122.7 KiB | 128 KiB | 7,159 (5.4 %) | 3,385 (1.3 %) | 33.5 (9.2 %) | 4 | 1.61 ns |
| Zephyr | M only, no PMP | +2.3 % | +0.9 .. +2.5 % | 125.5 KiB | 128 KiB | 7,159 (5.4 %) | 3,385 (1.3 %) | 33.5 (9.2 %) | 4 | 1.61 ns |
| Zephyr + U-mode | M+U, 8 PMPs | +4.6 % | +3.4 .. +5.4 % | 228.5 KiB | 256 KiB | 8,244 (6.2 %) | 3,690 (1.4 %) | 65.5 (17.9 %) | 4 | 2.40 ns |
| Zephyr + U-mode + TLS 1.3 | M+U, 8 PMPs | +4.3 % | +3.1 .. +5.1 % | 462.5 KiB | 512 KiB | 8,399 (6.3 %) | 3,694 (1.4 %) | 129.5 (35.5 %) | 4 | 1.01 ns |

Bare metal: ML-KEM-768 keygen / encaps / decaps 1.68 / 1.98 / 2.38 M cycles, ML-DSA-44
keygen / sign / verify 3.10 / 39.38 / 3.41 M cycles. All verdicts PASS (PQC KAT in all
five, isolation test in both U-mode configurations, TLS test in the last).

TLS 1.3 (X25519, ECDSA P-256, AES-128-GCM) in its user domain on the board: handshake
215.7 M cycles on the client side (4.31 s at 50 MHz) and 92.4 M on the server side
(1.85 s); a 1 KiB record 0.72 M cycles (14.5 ms) each way; 1275 + 771 handshake bytes;
Mbed TLS heap peak 24,016 of 32,768 B with both ends alive.

In short: an RTOS without isolation costs 0.3 % (FreeRTOS) to 2.3 % (Zephyr) of PQC
time on the same 128 KiB core. Isolation (Zephyr + U-mode) costs 4.6 % in time, +15 %
LUT for PMP and U-mode, and twice the BRAM, because its image (PMP regions padded to
powers of two, the PQC thread's own 64 KiB stack) needs 256 KiB. TLS 1.3 in a further
domain fits 512 KiB and leaves the PQC timing as it was. The WNS differs between the
cores by placement only; all close at 50 MHz.

## Answers to the questions behind this evaluation

**Does FreeRTOS support U-mode or PMP isolation?** Not on RISC-V. Its upstream RISC-V port
(`portable/GCC/RISC-V`) runs the scheduler and every task in M-mode and programs no PMP;
FreeRTOS-MPU exists for Arm Cortex-M only. A task can read any other task's memory. The
`freertos` configuration therefore runs on the core without PMP and U-mode. A FreeRTOS
build could at most lock a fixed PMP map at boot (code read-only, data not executable),
which does not separate tasks.

**Does TLS need isolation to be secure?** Not for what TLS itself promises: confidentiality
and integrity of the data on the wire, and authentication of the peer, hold whatever runs
next to the TLS stack, and most microcontroller TLS deployments have no isolation. What
isolation adds is protection of the long-term private key and the session keys from the
rest of the firmware: without it, one memory-safety bug in any other code on the device
(a parser, a driver, the application) can read the key, and an attacker with that key can
impersonate the device for its whole lifetime. So: TLS works without isolation; keeping
its keys secret against a compromised application needs it. It is also what device
security schemes ask for at higher levels (e.g. PSA Certified level 2, IEC 62443-4-2 SL3).

**Which TLS does Zephyr have?** No TLS stack of its own. TLS comes from Mbed TLS (here
4.1.1, with TF-PSA-Crypto 1.1.1 for the cryptography, both Zephyr modules): TLS 1.2 and
TLS 1.3, used directly (as here) or through Zephyr's TLS sockets. Post-quantum in it, as
of these versions:

- TF-PSA-Crypto has an experimental ML-DSA driver (`TF_PSA_CRYPTO_PQCP_MLDSA_ENABLED`,
  PQCP mldsa-native; ML-DSA-87 behind its own option), through the PSA signature API only.
  Neither X.509 (certificates) nor TLS (CertificateVerify) can use it.
- ML-KEM is not there at all, and TLS 1.3 has no KEM group (no ML-KEM-768 or
  X25519MLKEM768 key share).

So a post-quantum TLS 1.3 handshake needs code of our own in Mbed TLS (M5 next step: the
ML-KEM key share from `lib/common-pqc-lib-riscv`, then ML-DSA signatures).

**TLS with U-mode in Zephyr.** Mbed TLS runs in a user thread without changes: its
libraries' globals and Zephyr's Mbed TLS heap go into the TLS domain's partition
(`zephyr_library_app_memory`-style placement in `app/CMakeLists.txt`); the thread needs
access to the entropy device (`k_object_access_grant`). Zephyr's TLS sockets are the other
way: the TLS stack then runs in the kernel and the credentials stay there, out of the
user thread's reach, but that needs the network stack (not on this core).
