# Hardware

```
hw/
├── chipyard/   submodule: GSTL-ITU/chipyard (fork of ucb-bar/chipyard 1.15.0)
├── configs/
│   ├── src/    package rocketpqc: our Chipyard configs (M2), compiled into Chipyard's `chipyard` project
│   └── fpga/   package rocketpqc.fpga: Nexys Video configs (M3), compiled into `chipyard_fpga`
├── fpga/       FPGA flow helpers (M3)
│   ├── spad_init.py   zephyr.elf into the scratchpad BRAMs' initial contents
│   ├── program.tcl    JTAG programming (host Vivado)
│   ├── cost_table.py  LUT/FF/BRAM per block from Vivado's reports
│   └── udev-stub/     empty libudev for Vivado in the container
├── env.sh      environment for Chipyard (conda, RISCV, our Scala source directories)
└── setup.sh    make hw-setup
```

`hw/chipyard` is not checked out by `git submodule update --init` (`update = none` in
`.gitmodules`): Chipyard's full submodule set is many GB. M2 adds `make hw-setup`, which
checks it out with the submodules a Rocket simulation needs and runs Chipyard's
`build-setup.sh` (conda environment, toolchain collateral, CIRCT) in the `full` image.

The M2 config: `TinyRocketConfig` with `useUser = true` (U-mode; off in the stock
TinyRocket), `nPMPs = 8`, and a larger data scratchpad than the stock 16 KiB.
See [docs/DEVELOPMENT.md](../docs/DEVELOPMENT.md#hardware-side-chipyard-rocket).

M3 builds the same core for the Digilent Nexys Video with Chipyard's FPGA flow
(`hw/chipyard/fpga`, `SUB_PROJECT=nexysvideo`) and the host's Vivado:
`make fpga-bitstream`, `make check-fpga`. See
[docs/DEVELOPMENT.md](../docs/DEVELOPMENT.md#fpga-digilent-nexys-video).
