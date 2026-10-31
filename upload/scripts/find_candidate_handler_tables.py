from pathlib import Path

data = Path(__file__).parents[1].joinpath('outputs','jointbees_smtlink_stock_2m_work.bin').read_bytes()
N=len(data)

def read_u32(off):
    return int.from_bytes(data[off:off+4],'little')

min_run=40
candidates=[]
off=0
while off < N-4:
    # consider blocks of 4-byte words; look for run of min_run words where most are in 0x00c00000-0x00cfffff
    cur=0
    good=0
    while off+cur*4 < N-3 and cur < 1000:
        val = read_u32(off+cur*4)
        if 0x00C00000 <= (val & 0x00FFFFFF) <= 0x00CFFFFF and (val & 1):
            good += 1
        cur += 1
    if cur>=min_run and good >= int(cur*0.8):
        candidates.append((off,cur,good))
        off += cur*4
    else:
        off += 4

out = Path(__file__).parents[1].joinpath('outputs','handler_table_candidates.txt')
out.parent.mkdir(exist_ok=True)
with open(out,'w',encoding='utf-8') as f:
    f.write(f'Found {len(candidates)} candidates\n')
    for c in candidates:
        f.write(f'0x{c[0]:08x} words:{c[1]} good:{c[2]}\n')
print('Wrote', out)
