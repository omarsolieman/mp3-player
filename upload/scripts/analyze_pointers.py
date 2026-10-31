#!/usr/bin/env python3
import sys
import os

def load_strings(path):
    d = {}
    with open(path, 'r', encoding='utf-8') as f:
        for line in f:
            line=line.rstrip('\n')
            if not line: continue
            try:
                off_s, s = line.split(': ', 1)
                off = int(off_s, 16)
                d[off] = s
            except Exception:
                continue
    return d

def read_u32_le(data, off):
    if off+4 > len(data): return None
    return data[off] | (data[off+1]<<8) | (data[off+2]<<16) | (data[off+3]<<24)

def main(binpath, strings_path):
    data = open(binpath,'rb').read()
    strings = load_strings(strings_path)
    # Find 'Musica' or similar
    target = None
    for off,s in strings.items():
        if 'Musica' in s or 'musica' in s:
            target = off
            break
    if target is None:
        print('Could not find Musica string in strings list')
        # fallback: try yp3 version string
        for off,s in strings.items():
            if 'yp3_' in s:
                target = off
                break
    print(f'Chosen target string offset: {hex(target) if target else None}')

    # read word at 0x54000 (pointer table start observed in notes)
    table_addr = 0x054000
    w = read_u32_le(data, table_addr)
    if w is None:
        print('Could not read word at 0x054000')
        return
    print(f'Word at 0x054000 = 0x{w:08x}')

    if target:
        base = (w - target) & 0xffffffff
        print(f'Computed pointer base = 0x{base:08x}')
    else:
        base = None

    # build quick lookup of string offsets
    str_offsets = set(strings.keys())

    mappings = []
    if base is not None:
        for off in range(0, len(data)-3, 4):
            val = read_u32_le(data, off)
            if val is None: break
            cand = (val - base) & 0xffffffff
            if 0 <= cand < len(data) and cand in str_offsets:
                mappings.append((off, val, cand, strings.get(cand,'')))

    # Group contiguous runs
    runs = []
    if mappings:
        mappings.sort()
        run = [mappings[0]]
        for m in mappings[1:]:
            if m[0] == run[-1][0] + 4:
                run.append(m)
            else:
                runs.append(run)
                run = [m]
        runs.append(run)

    out = os.path.join('outputs', 'pointer_analysis.txt')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, 'w', encoding='utf-8') as f:
        f.write(f'Pointer base: 0x{base:08x}\n')
        f.write(f'Found {len(mappings)} mappings, {len(runs)} runs\n')
        for r in runs:
            if len(r) < 6: continue
            f.write(f'Run at file 0x{r[0][0]:08x} length {len(r)}\n')
            for ent in r[:30]:
                f.write(f'  0x{ent[0]:08x} -> 0x{ent[1]:08x} -> 0x{ent[2]:08x} : {ent[3]}\n')

    print(f'Wrote pointer analysis to {out}')

if __name__ == '__main__':
    if len(sys.argv) < 3:
        print('Usage: analyze_pointers.py <firmware.bin> <strings.txt>')
        sys.exit(1)
    main(sys.argv[1], sys.argv[2])
