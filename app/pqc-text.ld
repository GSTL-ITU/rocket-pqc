/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * ROM_START snippet: after Zephyr's reset code at 0x8000_0000 (__start, from
 * its vector table snippet), the PQC libraries' code at 0x8000_0100, sorted
 * by function name. freertos/link.ld.in puts it at the same address
 * in the same order, so that in every configuration the PQC code falls on
 * the same sets of TinyRocket's 4 KiB direct-mapped I-cache: the cycle
 * counts then differ by what the OS does, not by where the linker put code.
 */
. = ALIGN(256);
__pqc_text_start = .;
*libpqc_mldsa44.a:*(.text)
*libpqc_mldsa44.a:*(SORT_BY_NAME(.text.*))
*libpqc_mlkem768.a:*(.text)
*libpqc_mlkem768.a:*(SORT_BY_NAME(.text.*))
__pqc_text_end = .;
