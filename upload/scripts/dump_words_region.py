from pathlib import Path
import sys
start=int(sys.argv[1],0)
length=int(sys.argv[2],0)
b=Path(__file__).parents[1].joinpath('outputs','jointbees_smtlink_stock_2m_work.bin').read_bytes()
for off in range(start,start+length,4):
    v=int.from_bytes(b[off:off+4],'little')
    print(hex(off),hex(v),'LSB',v&1)
