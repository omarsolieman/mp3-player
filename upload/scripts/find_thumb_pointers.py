#!/usr/bin/env python3
import os

def read_u32_le(data, off):
    return data[off] | (data[off+1]<<8) | (data[off+2]<<16) | (data[off+3]<<24)

def main():
    base_dir = os.path.dirname(os.path.dirname(__file__))
    binpath = os.path.join(base_dir, 'outputs', 'jointbees_smtlink_stock_2m_work.bin')
    data = open(binpath,'rb').read()
    n = len(data)
    runs = []
    cur_run = []
    for off in range(0, n-3, 4):
        val = read_u32_le(data, off)
        if val & 1:
            cur_run.append((off,val))
        else:
            if len(cur_run) >= 6:
                runs.append(cur_run)
            cur_run = []
    if len(cur_run) >= 6:
        runs.append(cur_run)

    out = os.path.join(base_dir, 'outputs', 'thumb_pointer_runs.txt')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out,'w',encoding='utf-8') as f:
        f.write(f'Found {len(runs)} runs of >=6 contiguous thumb pointers\n')
        for r in runs:
            f.write(f'Run at 0x{r[0][0]:08x} length {len(r)}\n')
            for off,val in r[:40]:
                f.write(f'  0x{off:08x} -> 0x{val:08x}\n')
    print('Wrote', out, 'with', len(runs), 'runs')

if __name__ == '__main__':
    main()
