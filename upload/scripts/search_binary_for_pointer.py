from pathlib import Path
binp=Path('../outputs/jointbees_smtlink_stock_2m_work.bin')
b=binp.read_bytes()
ptr=0x00c558b4
le=ptr.to_bytes(4,'little')
occ=[]
for i in range(len(b)-4):
    if b[i:i+4]==le:
        occ.append(i)
print('occurrences:',len(occ))
for o in occ[:20]:
    print(hex(o), b[o-16:o+32].hex())
    # dump 12 bytes at o-4 in u32s
    seg=b[o-4:o+8]
    words=[int.from_bytes(seg[j:j+4],'little') for j in range(0,len(seg),4)]
    print('words around:', [hex(w) for w in words])
