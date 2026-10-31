from pathlib import Path
data=Path(__file__).parents[1].joinpath('outputs','jointbees_smtlink_stock_2m_work.bin').read_bytes()
N=len(data)

def u32(off):
    return int.from_bytes(data[off:off+4],'little')

results=[]
for off in range(0, N-12, 4):
    a=u32(off)
    b=u32(off+4)
    c=u32(off+8)
    if 0x00C50000 <= (a & 0x00FFFFFF) <= 0x00C6FFFF and (b & 1) and 0x00C00000 <= (b & 0x00FFFFFF) <= 0x00CFFFFF:
        # candidate menu entry struct
        results.append((off,a,b,c))

out=Path(__file__).parents[1].joinpath('outputs','menu_struct_candidates.txt')
out.parent.mkdir(exist_ok=True)
with open(out,'w') as f:
    f.write(f'Found {len(results)} candidates\n')
    for off,a,b,c in results[:200]:
        f.write(f'0x{off:06x} -> str:0x{a:08x} handler:0x{b:08x} extra:0x{c:08x}\n')
print('Wrote',out)
