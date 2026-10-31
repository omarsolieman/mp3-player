#!/usr/bin/env python3
import sys, os

def find_word_offsets(binpath, word):
    b = open(binpath,'rb').read()
    pat = word.to_bytes(4,'little')
    offs = []
    i = 0
    while True:
        i = b.find(pat, i)
        if i == -1: break
        offs.append(i)
        i += 1
    return offs

if __name__ == '__main__':
    base_dir = os.path.dirname(os.path.dirname(__file__))
    binpath = os.path.join(base_dir, 'outputs', 'jointbees_smtlink_stock_2m_work.bin')
    word = 0x00c558ad
    offs = find_word_offsets(binpath, word)
    out = os.path.join(base_dir, 'outputs', 'search_00c558ad.txt')
    with open(out,'w',encoding='utf-8') as f:
        f.write(f'Found {len(offs)} occurrences of 0x{word:08x}\n')
        for o in offs:
            f.write(f'0x{o:08x}\n')
    print('Wrote', out)
