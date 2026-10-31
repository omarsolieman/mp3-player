from pathlib import Path

out_dir=Path('../outputs')
orig=out_dir / 'jointbees_smtlink_stock_2m_work.bin'
if not orig.exists():
    raise SystemExit('original firmware not found at '+str(orig))
patched=out_dir / 'jointbees_trampoline_ebook_v2.bin'
# sector patch files produced earlier
sec_tramp=out_dir / 'patch_sector_001c4000.bin'
sec_label=out_dir / 'patch_sector_00054000.bin'

b=bytearray(orig.read_bytes())
print('original size', len(b))
# apply trampoline sector
if sec_tramp.exists():
    off=0x001c4000
    data=sec_tramp.read_bytes()
    b[off:off+len(data)]=data
    print('applied', sec_tramp.name, 'at', hex(off))
else:
    print('missing', sec_tramp)
# apply label-table sector
if sec_label.exists():
    off=0x00054000
    data=sec_label.read_bytes()
    b[off:off+len(data)]=data
    print('applied', sec_label.name, 'at', hex(off))
else:
    print('missing', sec_label)

patched.write_bytes(bytes(b))
print('wrote', patched)
