#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Put a program into TinyRocket's data scratchpad at elaboration time.

TinyRocket's only RAM is the D-cache in scratchpad mode. Chipyard generates it
as two data arrays (rocket-chip DCacheDataArray: rowBits 64 / subWordBits 32),
array i holding bytes 4i..4i+3 of every 8-byte row, at row index
(address - base) >> 3. Its memory compiler splits each 32-bit array into four
byte lanes, and lane j holds byte j of the array's word. All eight lanes are
instances of one module (split_rockettile_dcache_data_arrays_0_ext), and both
arrays of one module (rockettile_dcache_data_arrays_0_ext), so one `initial`
block cannot give them different contents.

This script, run on a generated-src directory after Chipyard's `verilog` step:

  1. reads the ELF's loadable segments (base 0x8000_0000) and writes one
     $readmemh file per lane: spad_<array>_<lane>.hex, one byte per line;
  2. appends to the *.top.mems.v file a copy of the array module per array
     (spad_array_<a>) and of the lane module per lane (spad_lane_<a>_<j>, with
     `initial $readmemh(...)`), and makes rockettile_dcache_data_arrays_<a>.sv
     instantiate spad_array_<a>.

Vivado turns the initial blocks into BRAM contents; Verilator loads them at
time 0. The first run keeps the generated files as *.orig and every later run
starts from those, so it can be repeated with a new ELF.

Usage: spad_init.py <generated-src/<long name>> <zephyr.elf>
"""

import re
import struct
import sys
from pathlib import Path

BASE = 0x8000_0000
ROW_BYTES = 8
ARRAYS = 2
LANES = 4
MEM = "rockettile_dcache_data_arrays_0_ext"
SPLIT = "split_" + MEM
MARKER = "// spad_init.py"


def elf_image(path, size):
    """Bytes of the PT_LOAD segments of a 32-bit little-endian ELF, from BASE."""
    data = Path(path).read_bytes()
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        sys.exit(f"{path}: not a 32-bit little-endian ELF")
    phoff, = struct.unpack_from("<I", data, 0x1C)
    phentsize, phnum = struct.unpack_from("<HH", data, 0x2A)
    image = bytearray(size)
    end = 0
    for i in range(phnum):
        p_type, p_offset, _vaddr, p_paddr, p_filesz, p_memsz = struct.unpack_from(
            "<IIIIII", data, phoff + i * phentsize)
        if p_type != 1 or p_memsz == 0:  # PT_LOAD
            continue
        start = p_paddr - BASE
        if start < 0 or start + p_memsz > size:
            sys.exit(f"segment 0x{p_paddr:08x}+0x{p_memsz:x} is outside the "
                     f"scratchpad 0x{BASE:08x}+0x{size:x}")
        image[start:start + p_filesz] = data[p_offset:p_offset + p_filesz]
        end = max(end, start + p_memsz)
    return image, end


def module_text(source, name):
    m = re.search(rf"^module {re.escape(name)}\(.*?^endmodule\n", source, re.S | re.M)
    if not m:
        sys.exit(f"module {name} not found")
    return m.group(0)


def original(path):
    """The file as Chipyard generated it (kept as <file>.orig)."""
    orig = path.with_name(path.name + ".orig")
    text = path.read_text()
    if MARKER not in text:  # freshly generated: (re)take it as the original
        orig.write_text(text)
    return orig.read_text()


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    gen = Path(sys.argv[1]).resolve()
    coll = gen / "gen-collateral"
    mems_v = next(coll.glob("*.top.mems.v"))
    conf = next(gen.glob("*.top.mems.conf")).read_text()
    m = re.search(rf"name {MEM} depth (\d+) width 32 ", conf)
    if not m:
        sys.exit(f"{MEM} (depth, width 32) not in the mems.conf")
    depth = int(m.group(1))
    size = depth * ROW_BYTES

    image, end = elf_image(sys.argv[2], size)
    rows = (end + ROW_BYTES - 1) // ROW_BYTES
    for a in range(ARRAYS):
        for j in range(LANES):
            lane = (image[r * ROW_BYTES + 4 * a + j] for r in range(rows))
            (coll / f"spad_{a}_{j}.hex").write_text("".join(f"{b:02x}\n" for b in lane))

    mems = original(mems_v)
    array_mod = module_text(mems, MEM)
    split_mod = module_text(mems, SPLIT)
    extra = [f"\n{MARKER}: scratchpad image, {end} bytes in {rows} of {depth} rows\n"]
    for a in range(ARRAYS):
        arr = array_mod.replace(f"module {MEM}(", f"module spad_array_{a}(", 1)
        for j in range(LANES):
            arr, n = re.subn(rf"\b{SPLIT} mem_0_{j} \(", f"spad_lane_{a}_{j} mem_0_{j} (", arr)
            if n != 1:
                sys.exit(f"{MEM}: instance mem_0_{j} not found")
            lane = split_mod.replace(f"module {SPLIT}(", f"module spad_lane_{a}_{j}(", 1)
            hexfile = coll / f"spad_{a}_{j}.hex"
            # Above 64K rows Vivado 2025.2 builds each lane from cascaded
            # RAMB36 pairs plus a mux, and place_design then fails DRC
            # REQP-1962 (the two halves of a cascade get different ADDR15
            # nets). Without cascades it uses 32K x 1 RAMB36s and a LUT mux.
            attr = "  (* cascade_height = 1 *)\n" if depth > 65536 else ""
            lane, n = re.subn(r"^(  reg \[7:0\] ram \[0:\d+\];\n)",
                              rf'{attr}\g<1>  initial $readmemh("{hexfile}", ram);\n', lane, flags=re.M)
            # the simulation's random memory init (RANDOMIZE_MEM_INIT) would
            # race with $readmemh at time 0
            lane, k = re.subn(r"`ifdef RANDOMIZE_MEM_INIT\n  _RAND_0 = .*?`endif // RANDOMIZE_MEM_INIT\n",
                              "", lane, flags=re.S)
            if n != 1 or k != 1:
                sys.exit(f"{SPLIT}: unexpected layout (ram declaration {n}, random init {k})")
            extra.append(lane)
        extra.append(arr)
    mems_v.write_text(mems + "".join(extra))

    for a in range(ARRAYS):
        wrapper = coll / f"rockettile_dcache_data_arrays_{a}.sv"
        text, n = re.subn(rf"^(\s*){MEM} ", rf"\g<1>spad_array_{a} ", original(wrapper), flags=re.M)
        if n != 1:
            sys.exit(f"{wrapper.name}: one instance of {MEM} expected, found {n}")
        wrapper.write_text(f"{MARKER}: instantiates spad_array_{a}\n" + text)

    print(f"spad_init: {end} bytes ({rows} rows of {depth}) into {ARRAYS}x{LANES} lanes, {coll}")


if __name__ == "__main__":
    main()
