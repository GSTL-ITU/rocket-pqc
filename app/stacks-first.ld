/* SPDX-License-Identifier: Apache-2.0 */
/*
 * The user threads' stacks (.user_stacks: PQC 64 KiB, TLS 16 KiB, ...) at the
 * start of .noinit, largest alignment first (CONFIG_LINKER_SORT_BY_ALIGNMENT),
 * instead of after the kernel's small stacks: with the PMP's power-of-two
 * alignment the 64 KiB PQC stack otherwise leaves a gap of almost 64 KiB
 * behind them. app/CMakeLists.txt adds this file, CONFIG_NOINIT_SNIPPET_FIRST
 * puts it first; Zephyr's own *(.user_stacks*) then matches nothing, and
 * app/stacks-range.ld sets the user-stack range to these stacks.
 */
app_user_stacks_start = .;
*(.user_stacks*)
app_user_stacks_end = .;
