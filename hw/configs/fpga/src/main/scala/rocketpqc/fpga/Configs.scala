// SPDX-License-Identifier: Apache-2.0
//
// rocket-pqc on the Digilent Nexys Video (XC7A200T). Compiled into Chipyard's
// chipyard_fpga sbt project (CHIPYARD_FPGA_EXTRA_SCALA_DIRS, hw/env.sh), since
// it uses the FPGA harness classes.
//
// Chipyard's own TinyRocketNexysVideoConfig puts UART-TSI (program loading from
// the host) on the board's USB-UART and removes the SiFive UART. Here the
// USB-UART is the SiFive UART instead, i.e. Zephyr's console, and the program
// comes with the bitstream: hw/fpga/spad_init.py initialises the scratchpad
// BRAMs from zephyr.elf, and the core starts at 0x8000_0000.

package rocketpqc.fpga

import org.chipsalliance.cde.config.Config
import org.chipsalliance.diplomacy.lazymodule.LazyRawModuleImp
import chipyard.harness.{HarnessBinder, HasHarnessInstantiators}
import chipyard.iobinders.UARTPort
import chipyard.fpga.nexysvideo.NexysVideoHarness

/** The SoC's (first) SiFive UART on the board's USB-UART (FT232R, J13). */
class WithNexysVideoUART extends HarnessBinder({
  case (th: HasHarnessInstantiators, port: UARTPort, chipId: Int) => {
    val nexys = th.asInstanceOf[LazyRawModuleImp].wrapper.asInstanceOf[NexysVideoHarness]
    nexys.io_uart_bb.bundle <> port.io
  }
})

/** Chipyard's WithTinyNexysVideoTweaks without UART-TSI: all clocks at
  * `freqMHz` from the board's 100 MHz oscillator, no DDR, no JTAG debug.
  */
class WithPQCNexysVideoTweaks(freqMHz: Double = 50) extends Config(
  new WithNexysVideoUART ++
  new chipyard.fpga.nexysvideo.WithNoDesignKey ++
  new sifive.fpgashells.shell.xilinx.WithNoNexysVideoShellDDR ++
  new chipyard.harness.WithSerialTLTiedOff ++
  new chipyard.harness.WithHarnessBinderClockFreqMHz(freqMHz) ++
  new chipyard.config.WithMemoryBusFrequency(freqMHz) ++
  new chipyard.config.WithFrontBusFrequency(freqMHz) ++
  new chipyard.config.WithSystemBusFrequency(freqMHz) ++
  new chipyard.config.WithPeripheryBusFrequency(freqMHz) ++
  new chipyard.config.WithControlBusFrequency(freqMHz) ++
  new chipyard.harness.WithAllClocksFromHarnessClockInstantiator ++
  new chipyard.clocking.WithPassthroughClockGenerator ++
  new chipyard.config.WithNoDebug ++
  new freechips.rocketchip.subsystem.WithoutTLMonitors)

/** TinyRocket with U-mode, 8 PMPs and a 512 KiB scratchpad (as
  * TinyRocketPQCConfig, but the UART at Chipyard's 115200 baud), starting at
  * 0x8000_0000.
  */
class TinyRocketPQCNexysVideoConfig extends Config(
  new WithPQCNexysVideoTweaks ++
  new rocketpqc.WithResetVector(0x80000000L) ++
  new chipyard.config.WithBroadcastManager ++
  new rocketpqc.WithPQCTinyCore(scratchpadKiB = 512, nPMPs = 8) ++
  new chipyard.TinyRocketConfig)

/** The same with a 256 KiB scratchpad: Zephyr + U-mode without TLS. */
class TinyRocketPQC256KNexysVideoConfig extends Config(
  new WithPQCNexysVideoTweaks ++
  new rocketpqc.WithResetVector(0x80000000L) ++
  new chipyard.config.WithBroadcastManager ++
  new rocketpqc.WithPQCTinyCore(scratchpadKiB = 256, nPMPs = 8) ++
  new chipyard.TinyRocketConfig)

/** The same with a 1 MiB scratchpad (~256 of the XC7A200T's 365 RAMB36). */
class TinyRocketPQC1MiBNexysVideoConfig extends Config(
  new WithPQCNexysVideoTweaks ++
  new rocketpqc.WithResetVector(0x80000000L) ++
  new chipyard.config.WithBroadcastManager ++
  new rocketpqc.WithPQCTinyCore(scratchpadKiB = 1024, nPMPs = 8) ++
  new chipyard.TinyRocketConfig)

/** For the cost table only: TinyRocketPQCNexysVideoConfig without U-mode
  * (useUser = false, as stock TinyRocket). Zephyr's userspace cannot run on it.
  */
class TinyRocketPQCNoUserNexysVideoConfig extends Config(
  new WithPQCNexysVideoTweaks ++
  new rocketpqc.WithResetVector(0x80000000L) ++
  new chipyard.config.WithBroadcastManager ++
  new rocketpqc.WithPQCTinyCore(scratchpadKiB = 512, nPMPs = 8, useUser = false) ++
  new chipyard.TinyRocketConfig)

/** The other way to run programs on the board: Chipyard's stock
  * WithTinyNexysVideoTweaks (UART-TSI on the USB-UART, no SiFive UART, the boot
  * ROM waits for the host). The host tool uart_tsi loads zephyr.elf over the
  * UART and prints what Zephyr writes through HTIF; no new bitstream per
  * program. Zephyr board: tinyrocket_pqc_nexys_video_tsi.
  */
class TinyRocketPQCNexysVideoTSIConfig extends Config(
  new chipyard.fpga.nexysvideo.WithTinyNexysVideoTweaks ++
  new chipyard.config.WithBroadcastManager ++
  new rocketpqc.WithPQCTinyCore(scratchpadKiB = 512, nPMPs = 8) ++
  new chipyard.TinyRocketConfig)

/** The smallest core of the RTOS comparison (Makefile CFG=bare, freertos,
  * zephyr): M-mode only, no PMP, 128 KiB scratchpad, SiFive UART console,
  * program preloaded. What a program that needs no isolation needs.
  */
class TinyRocketPQCNoPMP128KNexysVideoConfig extends Config(
  new WithPQCNexysVideoTweaks ++
  new rocketpqc.WithResetVector(0x80000000L) ++
  new chipyard.config.WithBroadcastManager ++
  new rocketpqc.WithPQCTinyCore(scratchpadKiB = 128, nPMPs = 0, useUser = false) ++
  new chipyard.TinyRocketConfig)

/** The same with 256 KiB, for an image that does not fit 128 KiB. */
class TinyRocketPQCNoPMP256KNexysVideoConfig extends Config(
  new WithPQCNexysVideoTweaks ++
  new rocketpqc.WithResetVector(0x80000000L) ++
  new chipyard.config.WithBroadcastManager ++
  new rocketpqc.WithPQCTinyCore(scratchpadKiB = 256, nPMPs = 0, useUser = false) ++
  new chipyard.TinyRocketConfig)
