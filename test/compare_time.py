#!/usr/bin/env python3
"""Time-aligned comparison of two OPL3 register dumps.

The FMK dump (fmkplay --regdump) emits one line per MUSICAL TICK at the
song's base tick rate (50 Hz).  The DRO dump (dro2regdump) emits one line
per OPL-update event, with frame boundaries delimited by delay commands;
its frames therefore do NOT align 1:1 with musical ticks.

To compare fairly we resample both to a common fixed time grid (default
100 Hz) using last-value-hold (OPL registers persist between writes), then
diff frame-by-frame.

The DRO frame times are recovered directly from the .dro delay commands.
The FMK frame times are frame_index / tick_rate (tick_rate read from the
loaded FMK, default 50).
"""
import sys
import struct

GRID_HZ = 100

def load_txt(path):
    frames = {}  # frame -> {0: bytes, 1: bytes}
    with open(path) as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            parts = line.split()
            if len(parts) < 3:
                continue
            frame = int(parts[0]); bank = int(parts[1])
            data = bytes.fromhex("".join(parts[2:]))
            frames.setdefault(frame, {})[bank] = data
    return frames

def dro_frame_times(dro_path):
    """Return list of cumulative times (seconds) for each DRO frame (frame 0 = 0)."""
    with open(dro_path, "rb") as f:
        magic = f.read(8)
        if magic != b"DBRAWOPL":
            raise ValueError("not a DRO")
        version = struct.unpack("<I", f.read(4))[0]
        if version != 2:
            raise ValueError("bad version")
        length = struct.unpack("<I", f.read(4))[0] * 2
        ms_total = struct.unpack("<I", f.read(4))[0]
        opl_type = f.read(1)[0]
        i_format = f.read(1)[0]
        i_compression = f.read(1)[0]
        cmd_delay_s = f.read(1)[0]
        cmd_delay_l = f.read(1)[0]
        conv_len = f.read(1)[0]
        conv = f.read(conv_len)
        data = f.read(length)

    # The DRO inter-frame delay unit.  DOSBox DRO v2 stores delays in
    # (cmd_delay_s, cmd_delay_l) code units; the real-time mapping is
    # derived from ms_total / number_of_delays.  We recover per-frame
    # seconds by distributing ms_total proportionally to the number of
    # delay ticks between frames.
    times = [0.0]
    cur = 0.0
    pos = 0
    frame_idx = 0
    ndelay = 0
    total_delay_units = 0
    # First pass: count delay units to compute unit->seconds scale.
    p = 0
    while p < len(data) - 1:
        idx = data[p]; val = data[p + 1]; p += 2
        if idx == cmd_delay_s:
            ndelay += 1; total_delay_units += val + 1
        elif idx == cmd_delay_l:
            ndelay += 1
            total_delay_units += (val + 1) * 256
    scale = (ms_total / 1000.0) / total_delay_units if total_delay_units else 0.0
    # Second pass: assign cumulative times per frame.
    p = 0
    while p < len(data) - 1:
        idx = data[p]; val = data[p + 1]; p += 2
        if idx == cmd_delay_s:
            cur += (val + 1) * scale
            frame_idx += 1
            times.append(cur)
        elif idx == cmd_delay_l:
            cur += (val + 1) * 256 * scale
            frame_idx += 1
            times.append(cur)
    return times

def resample_to_grid(frames, times, grid_hz):
    """frames: dict frame->{0,1} bytes. times: list len = len(frames)+1
    (times[0]=0 for frame0). Returns dict t_index -> {0,1} bytes held."""
    out = {}
    n = max(frames.keys())
    last0 = bytes(256); last1 = bytes(256)
    fi = 0
    max_t = times[-1]
    steps = int(max_t * grid_hz) + 1
    # iterate frames in order, holding last state until next frame time
    sorted_frames = sorted(frames.keys())
    fpos = 0
    for t in range(steps + 1):
        tsec = t / grid_hz
        while fpos + 1 < len(sorted_frames) and times[min(fpos + 1, len(times) - 1)] <= tsec:
            fpos += 1
        fb = frames[sorted_frames[fpos]]
        if 0 in fb: last0 = fb[0]
        if 1 in fb: last1 = fb[1]
        out[t] = (last0, last1)
    return out

def main():
    if len(sys.argv) < 4:
        sys.stderr.write("usage: compare_time.py <fmk.txt> <dro.txt> <carpet.dro> [--tickrate N]\n")
        return 1
    fmk_path, dro_path, dro_bin = sys.argv[1], sys.argv[2], sys.argv[3]
    tick_rate = 50
    dro_offset = 1   # DRO frame 0 is the pre-write reset state
    for i, a in enumerate(sys.argv[4:]):
        if a == "--tickrate":
            tick_rate = int(sys.argv[4 + i + 1])
        elif a == "--droff":
            dro_offset = int(sys.argv[4 + i + 1])

    fmk = load_txt(fmk_path)
    dro = load_txt(dro_path)
    dro_times = dro_frame_times(dro_bin)

    # FMK frame times: frame f -> f / tick_rate
    fmk_tdict = {f: f / tick_rate for f in fmk.keys()}

    # Resample: build per-frame time list aligned to frame indices
    fmk_sorted = sorted(fmk.keys())
    fmk_tlist = [fmk_tdict[f] for f in fmk_sorted]
    dro_sorted = sorted(dro.keys())
    dro_tlist = dro_times[:len(dro_sorted)]
    if len(dro_tlist) < len(dro_sorted):
        dro_tlist = dro_times[:len(dro_sorted)]

    fmk_grid = resample_to_grid(fmk, fmk_tlist, GRID_HZ)
    dro_grid = resample_to_grid(dro, dro_tlist, GRID_HZ)

    # compare common grid
    common = min(max(fmk_grid.keys()), max(dro_grid.keys()))
    mism = {}
    first = None
    total = 0; totmis = 0
    for t in range(common + 1):
        a0, a1 = fmk_grid[t]
        b0, b1 = dro_grid[t]
        total += 1
        for bank, (a, b) in ((0, (a0, b0)), (1, (a1, b1))):
            for r in range(256):
                if a[r] != b[r]:
                    totmis += 1
                    mism[(bank, r)] = mism.get((bank, r), 0) + 1
                    if first is None:
                        first = (t, bank, r, a[r], b[r])
    print("=== time-aligned comparison (grid %d Hz) ===" % GRID_HZ)
    print("grid frames compared : %d" % total)
    print("byte mismatches      : %d" % totmis)
    if first:
        t, bank, r, av, bv = first
        print("first divergence: t=%.2fs bank %d reg 0x%02X fmk=0x%02X dro=0x%02X"
              % (t / GRID_HZ, bank, r, av, bv))
    else:
        print("no divergences found")
    if mism:
        print("\n=== top mismatching registers ===")
        for (bank, r), c in sorted(mism.items(), key=lambda kv: -kv[1])[:40]:
            print("  bank%d reg 0x%02X : %d frames" % (bank, r, c))
    return 0

if __name__ == "__main__":
    sys.exit(main())
