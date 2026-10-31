from pathlib import Path
b=Path('../outputs/jointbees_smtlink_stock_2m_work.bin').read_bytes()
seq=b'Ebook'
occ=[i for i in range(len(b)) if b[i:i+len(seq)]==seq]
print('occurrences', len(occ))
for o in occ[:20]:
    print(hex(o))
    print(b[o-20:o+80].decode('ascii','replace'))
