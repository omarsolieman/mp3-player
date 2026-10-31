#!/usr/bin/env python3
import sys
import os

def is_printable(b):
    return 32 <= b <= 126

def extract(infile, outfile, min_len=4):
    data = open(infile, 'rb').read()
    n = len(data)
    results = []
    i = 0
    while i < n:
        if is_printable(data[i]):
            start = i
            sbytes = bytearray()
            while i < n and is_printable(data[i]):
                sbytes.append(data[i])
                i += 1
            if len(sbytes) >= min_len:
                try:
                    s = sbytes.decode('ascii')
                except Exception:
                    s = ''.join(chr(b) if 32<=b<=126 else '?' for b in sbytes)
                results.append((start, s))
        else:
            i += 1

    with open(outfile, 'w', encoding='utf-8') as f:
        for off, s in results:
            f.write(f"0x{off:08x}: {s}\n")

    print(f"Wrote {len(results)} strings to {outfile}")

if __name__ == '__main__':
    if len(sys.argv) < 2:
        print('Usage: extract_strings.py <firmware.bin> [out.txt]')
        sys.exit(1)
    infile = sys.argv[1]
    outfile = sys.argv[2] if len(sys.argv) > 2 else os.path.join('outputs', 'strings_extracted.txt')
    extract(infile, outfile)
