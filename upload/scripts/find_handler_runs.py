from pathlib import Path
p=Path(__file__).parents[1]/'outputs'/'jointbees_smtlink_stock_2m_work.bin'
data=p.read_bytes()
N=len(data)
min_run=52
runs=[]
for off in range(0, N-3, 4):
    cur=0
    while off+cur*4 < N-3:
        val=int.from_bytes(data[off+cur*4:off+cur*4+4],'little')
        if (val & 1) and (0x1001 <= (val & ~1) <= 0x1fffff):
            cur+=1
        else:
            break
    if cur>=min_run:
        runs.append((off,cur))
print('Found',len(runs),'runs')
for r in runs[:40]:
    print(hex(r[0]), r[1])
