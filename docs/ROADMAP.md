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
  image needs 78 KiB, so 128 KiB is the minimum; PQC (M3) and TLS (M4) need more. Sizes
  are powers of two (Zephyr's NAPOT regions, the scratchpad's sets).
- Elaborates and builds a Verilator simulator in the `full` image (`make hw-setup`, `make hw-sim`).
- Generated DTS: `riscv,pmpregions = <0x8>` and the new scratchpad size. Rocket's
  `riscv,isa` string has no U letter (rocket-chip `BaseTile.isaDTS`); U-mode is checked
  in `misa` (bit 20), which the app prints.

Zephyr board `boards/gstl/<board>` from the generated DTS; `CONFIG_PMP_SLOTS=8`.
Rerun M0 and M1 in the RTL simulation. Expected UART output: as M1, with the board name
and Rocket's `misa`:

```
*** Booting Zephyr OS build <zephyr commit> ***
rocket-pqc: hello from <board>
rocket-pqc: misa <0x...> (rv32<extensions>u), U-mode yes
...
ISOLATION TEST: PASS
```

## M3: PQC library under Zephyr

`lib/common-pqc-lib-riscv` (ML-KEM-768, ML-DSA-44) built as a Zephyr library, first on
QEMU, then in RTL simulation. The digests of keys, ciphertexts and signatures must equal
those of the native build of the same harness (as on HORNET and CVA6). Draft output:

```
ML-KEM-768 keygen <cycles> cycles digest <...>
ML-KEM-768 encaps <cycles> cycles digest <...>
ML-KEM-768 decaps <cycles> cycles digest <...>
ML-DSA-44 keygen ... sign ... verify ...
PQC KAT: PASS
```

Then the crypto code and the keys move into their own user-mode domain (M1 pattern):
other threads use them only through an API, and still fault on direct access.

## M4: TLS

TLS (Mbed TLS / TF-PSA-Crypto from the west workspace) using the PQC algorithms, first
between two Zephyr instances or Zephyr and a host on QEMU. Open question, to check
against the then-current Mbed TLS: which PQC key exchange and signature mechanisms its
TLS 1.3 stack supports, or how ours plug in.

## M5: FPGA

The M2 config on an FPGA board, the M1, M3 and M4 runs on the board.
