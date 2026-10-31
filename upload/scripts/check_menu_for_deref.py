from pathlib import Path
s=Path('../outputs/menu_struct_candidates.txt').read_text()
vals=[0x00c535c4,0x00c5391c,0x00c53c74,0x00c53fcc]
for v in vals:
    key='0x%08x'%v
    found=[l for l in s.splitlines() if key in l]
    print(key, 'found', len(found))
    for f in found[:5]: print(' ',f)
