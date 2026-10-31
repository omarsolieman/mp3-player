from pathlib import Path
out_dir=Path('../outputs')
orig=out_dir / 'jointbees_smtlink_stock_2m_work.bin'
if not orig.exists():
    raise SystemExit('original firmware not found at '+str(orig))
patched=out_dir / 'jointbees_trampoline_ebook_restored.bin'
backup=out_dir / 'backup_label_0x00054038.bin'
if not backup.exists():
    raise SystemExit('backup label file missing: '+str(backup))

b=bytearray(orig.read_bytes())
print('original size', len(b))
# restore 4 bytes at label pointer offset
lbl_off=0x00054038
orig_bytes=backup.read_bytes()
b[lbl_off:lbl_off+4]=orig_bytes
patched.write_bytes(bytes(b))
print('wrote restored image', patched)
