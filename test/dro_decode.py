#!/usr/bin/env python3
"""Correct DRO v2 decoder -> time-gridded OPL3 register snapshots.

Emits the same text format the player uses (`fmkplay --regdump`):
    <frame> 0 <256 hex bytes>   (bank 0, regs 0x00-0xFF)
    <frame> 1 <256 hex bytes>   (bank 1, regs 0x100-0x1FF)
where <frame> is a fixed-rate time index (default 50 Hz to match the
player's per-tick dump).
"""
import sys, struct

def parse_dro(path):
    d = open(path, "rb").read()
    assert d[:8] == b"DBRAWOPL", "not a DRO"
    version = struct.unpack_from("<I", d, 8)[0]
    assert version == 2, f"want DRO v2, got {version}"
    length_pairs = struct.unpack_from("<I", d, 12)[0]
    length_ms = struct.unpack_from("<I", d, 16)[0]
    hw_type = d[20]
    fmt = d[21]
    comp = d[22]
    short_code = d[23]
    long_code = d[24]
    codemap_len = d[25]
    codemap = d[26:26 + codemap_len]
    data = d[26 + codemap_len:]
    # data is pairs; iterate
    events = []          # (time_ms, bank, reg, val)
    t = 0.0
    i = 0
    n = length_pairs
    pairs = 0
    while i + 1 < len(data) and pairs < n:
        idx = data[i]; val = data[i + 1]; i += 2; pairs += 1
        if idx == short_code:
            t += (val + 1)               # short delay: (val+1) ms
        elif idx == long_code:
            t += (val + 1) * 256         # long delay: (val+1)*256 ms
        else:
            bank = 1 if (idx & 0x80) else 0
            reg = codemap[idx & 0x7F]
            events.append((t, bank, reg, val))
    return events, length_ms, hw_type

def snapshots(events, grid_hz, total_ms):
    regs = [[0] * 256, [0] * 256]
    nframes = int(total_ms * grid_hz / 1000) + 1
    out = []
    ei = 0
    N = len(events)
    for f in range(nframes):
        tcur = (f + 1) * 1000.0 / grid_hz   # apply all writes up to end of this frame
        while ei < N and events[ei][0] < tcur:
            _, bank, reg, val = events[ei]
            regs[bank][reg] = val
            ei += 1
        out.append((f,
                    bytes(regs[0]).hex(),
                    bytes(regs[1]).hex()))
    return out

if __name__ == "__main__":
    path = sys.argv[1] if len(sys.argv) > 1 else "carpet.dro"
    grid = int(sys.argv[2]) if len(sys.argv) > 2 else 50
    events, total_ms, hw = parse_dro(path)
    sys.stderr.write(f"DRO: {len(events)} reg-writes, {total_ms} ms, hw={hw}, grid={grid}Hz\n")
    for f, b0, b1 in snapshots(events, grid, total_ms):
        print(f"{f} 0 {b0}")
        print(f"{f} 1 {b1}")
