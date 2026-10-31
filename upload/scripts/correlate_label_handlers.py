from pathlib import Path
binp=Path(__file__).parents[1].joinpath('outputs','jointbees_smtlink_stock_2m_work.bin')
data=binp.read_bytes()

def u32(off):
    return int.from_bytes(data[off:off+4],'little')

# read label table at 0x54000 (52 entries)
label_off=0x54000
labels=[]
for i in range(52):
    labels.append(u32(label_off + i*4))

mc=Path(__file__).parents[1].joinpath('outputs','menu_struct_candidates.txt').read_text()

out_lines=[f'Pointer base candidates from label table at 0x{label_off:06x}\n']
for idx,val in enumerate(labels):
    s=f'idx {idx} ptr 0x{val:08x}'
    # search in menu_struct_candidates for this pointer
    if f'0x{val:08x}' in mc:
        # collect lines containing it
        hits=[l for l in mc.splitlines() if f'0x{val:08x}' in l]
        s += ' -> found in candidates: ' + ';'.join(hits[:5])
    out_lines.append(s)

out=Path(__file__).parents[1].joinpath('outputs','label_to_handler_correlations.txt')
out.write_text('\n'.join(out_lines))
print('Wrote',out)
