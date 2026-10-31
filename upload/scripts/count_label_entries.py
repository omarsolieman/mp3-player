#!/usr/bin/env python3
from pathlib import Path
path=Path(__file__).parents[1]/'outputs'/'jointbees_smtlink_stock_2m_work.bin'
data=path.read_bytes()
off=0x54000
count=0
for i in range(off, len(data)-3,4):
    val = int.from_bytes(data[i:i+4],'little')
    if (val & 0x00FF0000) == 0x00C50000:
        count+=1
    else:
        break
print(count)
