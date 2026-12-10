# SPDX-License-Identifier: Apache-2.0
#
# Program the FPGA over JTAG:
#   vivado -mode batch -source program.tcl -tclargs <file.bit> [jtag_hz]
# Runs on the host (make fpga-program): it needs the board's USB JTAG
# (Digilent FT2232) and Vivado's cable drivers/udev rules. With the default
# JTAG clock the hardware server found the cable but no device on the chain;
# 1-3 MHz works.

set bit [lindex $argv 0]
set hz [expr {[llength $argv] > 1 ? [lindex $argv 1] : 3000000}]
open_hw_manager
connect_hw_server -allow_non_jtag
# The Digilent cable shows up as two targets (serial ...A71F and ...A71FB), in
# no fixed order; only one of them has the FPGA on its chain.
set dev ""
foreach target [get_hw_targets] {
    current_hw_target $target
    set_property PARAM.FREQUENCY $hz [current_hw_target]
    if {[catch {open_hw_target -quiet}]} { continue }
    set dev [lindex [get_hw_devices -quiet xc7a200t*] 0]
    if {$dev ne ""} { break }
    close_hw_target -quiet
}
if {$dev eq ""} {
    puts "ERROR: no xc7a200t on any JTAG target: [get_hw_targets]"
    exit 1
}
current_hw_device $dev
set_property PROGRAM.FILE $bit $dev
program_hw_devices $dev
puts "PROGRAMMED $dev with $bit (JTAG $hz Hz)"
close_hw_target
disconnect_hw_server
close_hw_manager
