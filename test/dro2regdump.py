#!/usr/bin/env python3
"""dro2regdump - Recreate the OPL3 playing loop of a .dro (DOSBox Raw OPL v2.0)
file and dump the register contents of both OPL3 register banks to a text file.

Dump format (two lines per frame, one per OPL3 register bank):
    <frame_num> 0 <256 reg bytes as hex>
    <frame_num> 1 <256 reg bytes as hex>

The two banks correspond to the two OPL3 register banks (0x000-0x0FF and
0x100-0x1FF) used by a single OPL3 chip.
"""

import sys
import struct


def read_u8(f):
    b = f.read(1)
    if not b:
        raise EOFError("unexpected EOF")
    return b[0]


def read_u32(f):
    b = f.read(4)
    if len(b) < 4:
        raise EOFError("unexpected EOF")
    return struct.unpack("<I", b)[0]


def load_dro(path):
    with open(path, "rb") as f:
        magic = f.read(8)
        if magic != b"DBRAWOPL":
            raise ValueError("not a DOSBox Raw OPL file (bad magic)")
        version = read_u32(f)
        if version != 0x2:
            raise ValueError("unsupported DRO version: %d" % version)

        length = read_u32(f)            # number of (index,value) pairs? stored *2 actually
        length *= 2                     # stored in file as number of byte pairs
        f.read(4)                       # length in milliseconds
        opl_type = read_u8(f)           # 0=OPL2, 1=Dual OPL2, 2=OPL3
        i_format = read_u8(f)
        if i_format != 0:
            raise ValueError("unsupported data format: %d" % i_format)
        i_compression = read_u8(f)
        if i_compression != 0:
            raise ValueError("unsupported compression: %d" % i_compression)
        cmd_delay_s = read_u8(f)
        cmd_delay_l = read_u8(f)
        conv_table_len = read_u8(f)

        conv_table = f.read(conv_table_len)
        if len(conv_table) < conv_table_len:
            raise EOFError("unexpected EOF reading codemap")

        data = f.read(length)
        if len(data) < length:
            raise EOFError("unexpected EOF reading OPL data")

    return {
        "opl_type": opl_type,
        "cmd_delay_s": cmd_delay_s,
        "cmd_delay_l": cmd_delay_l,
        "conv_table": conv_table,
        "data": data,
    }


def run(dro):
    cmd_delay_s = dro["cmd_delay_s"]
    cmd_delay_l = dro["cmd_delay_l"]
    conv_table = dro["conv_table"]
    data = dro["data"]
    conv_table_len = len(conv_table)

    # Two OPL3 register banks, 256 bytes each.
    reg_banks = [bytearray(256), bytearray(256)]

    frames = []
    pos = 0
    length = len(data)
    frame_num = 0

    # Dump the initial (reset) state as frame 0.
    frames.append((frame_num, bytearray(reg_banks[0]), bytearray(reg_banks[1])))

    while pos < length:
        i_index = data[pos]
        i_value = data[pos + 1]
        pos += 2

        if i_index == cmd_delay_s:
            # Short delay: a new frame boundary (state snapshot taken after the
            # pending writes of this frame). Take a snapshot of current state.
            frame_num += 1
            frames.append((frame_num, bytearray(reg_banks[0]), bytearray(reg_banks[1])))
        elif i_index == cmd_delay_l:
            # Long delay: also a frame boundary.
            frame_num += 1
            frames.append((frame_num, bytearray(reg_banks[0]), bytearray(reg_banks[1])))
        else:
            # Normal write.
            if i_index & 0x80:
                # High bit means use second chip in dual-OPL2 config. We still
                # map this into the second OPL3 register bank.
                chip = 1
                i_index &= 0x7F
            else:
                chip = 0

            if i_index >= conv_table_len:
                raise ValueError("index beyond end of codemap table (corrupted .dro?)")
            reg = conv_table[i_index]

            if 0 <= reg < 256:
                reg_banks[chip][reg] = i_value

    return frames


def dump_txt(frames, out_path):
    with open(out_path, "w") as out:
        for frame_num, bank0, bank1 in frames:
            out.write("%d 0 %s\n" % (frame_num, bank0.hex()))
            out.write("%d 1 %s\n" % (frame_num, bank1.hex()))


def main():
    if len(sys.argv) != 3:
        sys.stderr.write("usage: dro2regdump <input.dro> <output.txt>\n")
        return 1

    in_path = sys.argv[1]
    out_path = sys.argv[2]

    dro = load_dro(in_path)
    frames = run(dro)
    dump_txt(frames, out_path)

    sys.stderr.write("wrote %d frames to %s\n" % (len(frames), out_path))
    return 0


if __name__ == "__main__":
    sys.exit(main())
