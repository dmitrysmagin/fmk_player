#!/usr/bin/env python3
"""Compare two OPL3 register dumps (fmkplay --regdump vs dro2regdump).

Both files share the format:
    <frame> <bank> <256 hex bytes>

The DRO dump's frame 0 is the pre-write reset state (all zeros); the FMK
dump's frame 0 is already after the first musical tick.  Hence FMK frame i
corresponds to DRO frame i+1.  Use --offset to control this.

For each aligned frame we diff bank0 and bank1 byte-by-byte and report the
registers that differ.  A summary groups discrepancies by register offset.
"""
import sys

def load(path):
    banks = {}  # frame -> {0: bytes, 1: bytes}
    with open(path) as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            parts = line.split()
            if len(parts) < 3:
                continue
            frame = int(parts[0])
            bank = int(parts[1])
            hexstr = "".join(parts[2:])  # fmk dump is space-separated, dro is concatenated
            data = bytes.fromhex(hexstr)
            banks.setdefault(frame, {})[bank] = data
    return banks

def main():
    if len(sys.argv) < 3:
        sys.stderr.write("usage: compare.py <fmk.txt> <dro.txt> [--offset N] [--maxframes N]\n")
        return 1

    fmk_path, dro_path = sys.argv[1], sys.argv[2]
    offset = 1
    maxframes = None
    args = sys.argv[3:]
    i = 0
    while i < len(args):
        if args[i] == "--offset":
            offset = int(args[i + 1]); i += 2
        elif args[i] == "--maxframes":
            maxframes = int(args[i + 1]); i += 2
        else:
            i += 1

    fmk = load(fmk_path)
    dro = load(dro_path)

    fmk_frames = sorted(fmk.keys())
    dro_frames = sorted(dro.keys())

    # align: fmk frame f -> dro frame f + offset
    reg_mismatch = {}   # (bank, reg) -> count
    first_div = None
    total_compared = 0
    total_mismatch = 0

    for f in fmk_frames:
        df = f + offset
        if df not in dro:
            continue
        if maxframes is not None and f >= maxframes:
            break
        for bank in (0, 1):
            a = fmk[f].get(bank)
            b = dro[df].get(bank)
            if a is None or b is None:
                continue
            total_compared += 1
            for r in range(256):
                if a[r] != b[r]:
                    total_mismatch += 1
                    reg_mismatch[(bank, r)] = reg_mismatch.get((bank, r), 0) + 1
                    if first_div is None:
                        first_div = (f, df, bank, r, a[r], b[r])

    print("=== comparison (fmk frame f <-> dro frame f+%d) ===" % offset)
    print("frames compared : %d" % total_compared)
    print("byte mismatches : %d" % total_mismatch)
    if first_div:
        f, df, bank, r, av, bv = first_div
        print("first divergence: fmk frame %d (dro %d) bank %d reg 0x%02X  fmk=0x%02X dro=0x%02X"
              % (f, df, bank, r, av, bv))
    else:
        print("no divergences found")

    if reg_mismatch:
        print("\n=== mismatching registers (bank,reg): count ===")
        items = sorted(reg_mismatch.items(), key=lambda kv: -kv[1])
        for (bank, r), c in items[:40]:
            print("  bank%d reg 0x%02X : %d frames" % (bank, r, c))

    return 0

if __name__ == "__main__":
    sys.exit(main())
