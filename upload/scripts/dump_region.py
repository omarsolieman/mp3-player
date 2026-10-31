#!/usr/bin/env python3
import sys, os

def hexdump(data, start=0, width=16):
    lines=[]
    for i in range(0,len(data),width):
        chunk = data[i:i+width]
        hexs = ' '.join(f'{b:02x}' for b in chunk)
        ascii_ = ''.join(chr(b) if 32<=b<127 else '.' for b in chunk)
        lines.append(f'{start+i:08x}  {hexs:<48}  {ascii_}')
    return '\n'.join(lines)

def main(binpath, offset, size):
    data = open(binpath,'rb').read()
    seg = data[offset:offset+size]
    print(hexdump(seg, start=offset))

if __name__=='__main__':
    if len(sys.argv) < 4:
        print('Usage: dump_region.py <bin> <offset_hex> <size>')
        sys.exit(1)
    binpath = sys.argv[1]
    offset = int(sys.argv[2],16)
    size = int(sys.argv[3],0)
    main(binpath, offset, size)
