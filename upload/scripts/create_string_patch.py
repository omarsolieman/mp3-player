from pathlib import Path

fw=Path('../outputs/jointbees_smtlink_stock_2m_work.bin').read_bytes()
old=b'No Ebooks Detected'
new=b'Hello World!!!!!!!'
if len(old)!=len(new):
    raise SystemExit('length mismatch')
occ=[i for i in range(len(fw)-len(old)) if fw[i:i+len(old)]==old]
print('found', len(occ), 'occurrences')
for o in occ:
    sector_off=(o//4096)*4096
    print('occurrence at',hex(o),'sector',hex(sector_off))
    sec=bytearray(fw[sector_off:sector_off+4096])
    # replace within sector
    idx=o-sector_off
    sec[idx:idx+len(old)]=new
    outdir=Path('../outputs')
    fname=outdir/ f'patch_sector_{sector_off:08x}_hello.bin'
    fname.write_bytes(bytes(sec))
    print('wrote', fname)
