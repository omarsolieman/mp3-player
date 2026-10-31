from pathlib import Path
b=Path('../outputs/jointbees_smtlink_stock_2m_work.bin').read_bytes()
val=0x00c558b4
seq=val.to_bytes(4,'little')
occ=[i for i in range(len(b)-3) if b[i:i+4]==seq]
print('occurrences of value as dword:', len(occ))
for o in occ[:20]:
    print(hex(o), 'file_off')
