#!/usr/bin/env python3
import sys, os

def read_u32_le(data, off):
    return data[off] | (data[off+1]<<8) | (data[off+2]<<16) | (data[off+3]<<24)

def find_string_offsets(strings_file, keywords):
    offs = {}
    with open(strings_file,'r',encoding='utf-8') as f:
        for line in f:
            if ': ' not in line: continue
            off_s, s = line.split(': ',1)
            off = int(off_s,16)
            for kw in keywords:
                if kw in s:
                    offs.setdefault(kw, []).append((off,s.strip()))
    return offs

def scan_for_pointers(binfile, base, targets):
    data = open(binfile,'rb').read()
    n = len(data)
    matches = {k:[] for k in targets}
    for off in range(0, n-3, 4):
        val = read_u32_le(data, off)
        for k, toffs in targets.items():
            for toff, s in toffs:
                if val == (base + toff) & 0xffffffff:
                    matches[k].append((off, val, toff, s))
    return matches

def main():
    base_dir = os.path.dirname(os.path.dirname(__file__))
    binfile = os.path.join(base_dir, 'outputs', 'jointbees_smtlink_stock_2m_work.bin')
    strings = os.path.join(base_dir, 'outputs', 'strings_extracted.txt')
    base = 0x00c01588
    keywords = ['Musica','Ebook','Ebook','Bluetooth','yp3_']
    found = find_string_offsets(strings, keywords)
    matches = scan_for_pointers(binfile, base, found)
    out = os.path.join(base_dir, 'outputs', 'label_pointer_map.txt')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out,'w',encoding='utf-8') as f:
        f.write(f'Pointer base 0x{base:08x}\n')
        for k, entries in matches.items():
            f.write(f'\n== {k} ({len(entries)} matches) ==\n')
            for off,val,toff,s in entries:
                f.write(f'0x{off:08x} -> 0x{val:08x} -> 0x{toff:08x} : {s}\n')
    print('Wrote', out)

if __name__ == '__main__':
    main()
