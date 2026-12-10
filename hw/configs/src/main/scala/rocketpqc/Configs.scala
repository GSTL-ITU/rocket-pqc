// SPDX-License-Identifier: Apache-2.0
//
// rocket-pqc hardware configurations (Chipyard / rocket-chip).
//
// A Chipyard "Config" is a chain of fragments, `new A ++ new B ++ ...`, read
// from right to left: B sets parameters, A changes what B set. Each fragment
// is a partial function from a parameter key to a value; `up(key)` is the
// value from the fragments further right. Elaboration (Chisel) then builds the
// hardware from the final parameters.

package rocketpqc

import org.chipsalliance.cde.config.Config
import freechips.rocketchip.devices.tilelink.BootROMLocated
import freechips.rocketchip.rocket.RocketTileConfig

/** Changes the Rocket tile(s) of the configuration to the right:
  *
  *  - `useUser = true`: U-mode. With1TinyCore leaves it at the
  *    RocketCoreParams default (false), so stock TinyRocket is M-mode only.
  *    (false only to measure what U-mode costs.)
  *  - `nPMPs`: number of PMP entries; Zephyr's CONFIG_PMP_SLOTS must match.
  *  - the data scratchpad (the D-cache in scratchpad mode at 0x8000_0000, the
  *    only memory of TinyRocket): `scratchpadKiB` KiB = nSets x blockBytes
  *    (64 B), one way. nSets is a power of two, so the size is too.
  */
class WithPQCTinyCore(scratchpadKiB: Int = 512, nPMPs: Int = 8, useUser: Boolean = true) extends RocketTileConfig(tile =>
  tile.copy(
    core = tile.core.copy(useUser = useUser, nPMPs = nPMPs),
    dcache = tile.dcache.map { d =>
      require(d.scratch.isDefined, "WithPQCTinyCore expects a D-cache in scratchpad mode (With1TinyCore)")
      val nSets = scratchpadKiB * 1024 / d.blockBytes
      require(nSets > 0 && (nSets & (nSets - 1)) == 0, s"scratchpad of $scratchpadKiB KiB: not a power of two")
      d.copy(nSets = nSets)
    }
  )
)

/** Starts the core at `addr` instead of the boot ROM's wait loop (the ROM's
  * `hang` address is the reset vector). With a program already in the
  * scratchpad (FPGA bitstream, preloaded simulation memory) nobody has to load
  * it over TSI and wake the core. The boot ROM itself stays (with the DTB).
  */
class WithResetVector(addr: BigInt) extends Config((site, here, up) => {
  case BootROMLocated(x) => up(BootROMLocated(x)).map(_.copy(hang = addr))
})

/** UART baud rate for RTL simulation: 500 MHz pbus / 160. At Chipyard's
  * 115200 a character takes ~43k cycles, and the Verilator run spends most of
  * its time shifting UART bits. The fragment sets the UART's reset divisor and
  * the harness's UART adapter; the RTL is otherwise the same. Zephyr's board
  * devicetree (current-speed) must match.
  */
object SimUART { val baud: BigInt = 3125000 }

/** Chipyard's TinyRocketConfig (RV32IMAC, no VM, no L2, no memory port, all
  * memory in the scratchpad) with U-mode, 8 PMPs and a 512 KiB scratchpad.
  */
class TinyRocketPQCConfig extends Config(
  new chipyard.config.WithUARTInitBaudRate(SimUART.baud) ++
  new WithPQCTinyCore(scratchpadKiB = 512, nPMPs = 8) ++
  new chipyard.TinyRocketConfig)

/** The same with the largest scratchpad we plan for (1 MiB). */
class TinyRocketPQC1MiBConfig extends Config(
  new chipyard.config.WithUARTInitBaudRate(SimUART.baud) ++
  new WithPQCTinyCore(scratchpadKiB = 1024, nPMPs = 8) ++
  new chipyard.TinyRocketConfig)

/** TinyRocketPQCConfig that starts at 0x8000_0000 without TSI: to check in
  * Verilator the scratchpad image of the FPGA flow (hw/fpga/spad_init.py).
  */
class TinyRocketPQCPreloadConfig extends Config(
  new WithResetVector(0x80000000L) ++
  new TinyRocketPQCConfig)
