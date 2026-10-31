from pathlib import Path
ptr_base=0x00c01588
fw=Path('../outputs/jointbees_smtlink_stock_2m_work.bin').read_bytes()
matches=Path('../outputs/handler_run_matches.txt').read_text().splitlines()
out=Path('../outputs/handler_matches_dump.txt')
lines=[]
for m in matches:
    try:
        v=int(m,16)
    except:
        continue
    fo=v-ptr_base
    if fo<0 or fo>=len(fw):
        lines.append(f'{m} -> file offset out of range: {fo}')
        continue
    seg=fw[fo:fo+128]
    hexs=' '.join(f"{b:02x}" for b in seg[:64])
    ascs=''.join(chr(b) if 32<=b<127 else '.' for b in seg[:64])
    lines.append(f'{m} -> file_off {hex(fo)}')
    lines.append(hexs)
    lines.append(ascs)
    lines.append('')
out.write_text('\n'.join(lines))
print('wrote', out)
