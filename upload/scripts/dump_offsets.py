from pathlib import Path
b=Path('../outputs/jointbees_smtlink_stock_2m_work.bin').read_bytes()
def dump(off,lenr=64):
    seg=b[off:off+lenr]
    print(hex(off))
    print(''.join(chr(c) if 32<=c<127 else '.' for c in seg))
    print(seg.hex())

for off in [0x5432c, 0x5435f, 0x54332, 0x54376]:
    dump(off,80)
