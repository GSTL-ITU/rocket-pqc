// SPDX-License-Identifier: Apache-2.0
//
// Configurations for the bare-metal vs Zephyr evaluation (area only: the
// core-only out-of-context runs implement their RocketTile). All have the
// 128 KiB scratchpad the largest bare-metal image needs, so that the cost of
// isolation can be told apart from the cost of Zephyr's larger memory:
//
//   NoPMP128K  M only, no PMP      the least a bare-metal program needs
//   NoUser128K M only, 8 PMPs      + the PMP registers and checkers
//   User128K   M+U, 8 PMPs         + U-mode: what Zephyr's isolation needs
//   (TinyRocketPQCNexysVideoTSIConfig, 512 KiB: + the memory Zephyr's image needs)
//
// Chipyard's UART-TSI harness as in TinyRocketPQCNexysVideoTSIConfig.

package rocketpqc.fpga

import org.chipsalliance.cde.config.Config

class TinyRocketPQCNoPMP128KTSIConfig extends Config(
  new chipyard.fpga.nexysvideo.WithTinyNexysVideoTweaks ++
  new chipyard.config.WithBroadcastManager ++
  new rocketpqc.WithPQCTinyCore(scratchpadKiB = 128, nPMPs = 0, useUser = false) ++
  new chipyard.TinyRocketConfig)

class TinyRocketPQCNoUser128KTSIConfig extends Config(
  new chipyard.fpga.nexysvideo.WithTinyNexysVideoTweaks ++
  new chipyard.config.WithBroadcastManager ++
  new rocketpqc.WithPQCTinyCore(scratchpadKiB = 128, nPMPs = 8, useUser = false) ++
  new chipyard.TinyRocketConfig)

class TinyRocketPQCUser128KTSIConfig extends Config(
  new chipyard.fpga.nexysvideo.WithTinyNexysVideoTweaks ++
  new chipyard.config.WithBroadcastManager ++
  new rocketpqc.WithPQCTinyCore(scratchpadKiB = 128, nPMPs = 8) ++
  new chipyard.TinyRocketConfig)
