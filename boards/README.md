# Boards and SoCs

Out-of-tree Zephyr boards and SoCs. Zephyr finds them through `zephyr/module.yml`
(`board_root: .`, `soc_root: .`, `dts_root: .`). Layout (Zephyr's hardware model v2):

- `soc/<vendor>/<soc>/`: `soc.yml`, `Kconfig.soc` (declares the SoC symbol),
  `Kconfig` (what the SoC selects), `Kconfig.defconfig` (defaults), `CMakeLists.txt`
  (linker script), headers the drivers include (`soc.h`, `pinctrl_soc.h`).
- `boards/<vendor>/<board>/`: `board.yml`, `Kconfig.<board>` (selects the SoC),
  `<board>.dts`, `<board>_defconfig`, `<board>.yaml` (twister metadata).
- `dts/riscv/gstl/tinyrocket_pqc.dtsi`: the SoC's nodes, shared by the boards below;
  each board sets only the clock rates and the UART speed of its hardware
  (`&pbus_clk`, `&cpu0` `timebase-frequency`, `&uart0` `current-speed`).

## `tinyrocket_pqc` (`soc/gstl/tinyrocket_pqc`, `boards/gstl/tinyrocket_pqc`)

Chipyard's `TinyRocketPQCConfig` (`hw/configs`) in RTL simulation. The devicetree is
written from the one Chipyard generates (`make hw-verilog`); addresses, IRQs and clocks
are copied from it:

| Node | Address | Zephyr driver (compatible) |
|---|---|---|
| scratchpad, `zephyr,sram` | `0x8000_0000`, 512 KiB | `sifive,dtim0` (memory only) |
| CLINT, timer | `0x200_0000`, mtime `0x200_bff8`, mtimecmp `0x200_4000` | `riscv,machine-timer`, 500 kHz |
| PLIC | `0xc00_0000`, 1 source | `sifive,plic-1.0.0` |
| UART | `0x1002_0000`, PLIC source 1 | `sifive,uart0`, pbus 500 MHz |

- `CONFIG_XIP=n`: the harness writes the ELF into the scratchpad over TSI, and code
  runs from there (`__start` at `0x8000_0000`).
- `CONFIG_PMP_SLOTS=8` comes from the SoC (`riscv,pmpregions = <8>` in the generated
  DTS; Zephyr's `riscv` CPU binding has no such property).
- UART at 3.125 Mbaud: `TinyRocketPQCConfig` sets it with
  `WithUARTInitBaudRate`, so that simulation is not dominated by UART bit times.
- `CONFIG_UART_SIFIVE_PORT_0=y`: the SiFive driver creates its ports from Kconfig, not
  from the devicetree alone.
- `pinctrl_soc.h` is a stub: the SiFive UART driver includes `pinctrl.h`, which needs
  it, but this SoC has no pin multiplexer (`CONFIG_PINCTRL` off).

Build and run: `make build BOARD=tinyrocket_pqc`, then `make hw-run BOARD=tinyrocket_pqc`.

## `tinyrocket_pqc_nexys_video` (`boards/gstl/tinyrocket_pqc_nexys_video`)

`TinyRocketPQCNexysVideoConfig` (`hw/configs/fpga`) on the Digilent Nexys Video (M3).
Same SoC and memory map; from its generated devicetree: all buses at 50 MHz, `mtime` at
50 kHz. The SiFive UART is wired to the board's USB-UART (J13) at 115200 baud.

- There is no loader: `hw/fpga/spad_init.py` puts `zephyr.elf` into the scratchpad's
  BRAM initial contents, and the core starts at `0x8000_0000` (`make fpga-bitstream`
  builds this board first).
- `CONFIG_SYS_CLOCK_TICKS_PER_SEC=1000`: with a 50 kHz `mtime`, Zephyr's default 10 kHz
  tick would be 5 timer counts.
- No `CONFIG_POWEROFF`: nothing on the board reads `tohost`.

## `tinyrocket_pqc_nexys_video_tsi` (`boards/gstl/tinyrocket_pqc_nexys_video_tsi`)

The alternative without a preload: `TinyRocketPQCNexysVideoTSIConfig`, Chipyard's stock
Nexys Video setup, where the USB-UART carries UART-TSI and the host tool `uart_tsi`
(fesvr) loads the ELF. That hardware has no SiFive UART (`/delete-node/ &uart0`), so the
console is HTIF: `CONFIG_TINYROCKET_PQC_HTIF_CONSOLE` sends each line to `uart_tsi` as a
`write(1, ...)` system call (`soc/gstl/tinyrocket_pqc/htif.c`), and `sys_poweroff()` ends
the run with exit code 0. `make check-fpga-tsi`.
