from pathlib import Path
try:
    from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB
except Exception as e:
    raise SystemExit('capstone required: '+str(e))

ptr_base=0x00c01588
fw=Path('../outputs/jointbees_smtlink_stock_2m_work.bin').read_bytes()
matches=Path('../outputs/handler_run_matches.txt').read_text().splitlines()
out=Path('../outputs/handler_calls_566xx.txt')
md=Cs(CS_ARCH_ARM, CS_MODE_THUMB)
md.detail=False
lines=[]
for l in matches:
    try:
        v=int(l.strip(),16)
    except:
        continue
    # focus on 0x00c56600 - 0x00c567ff
    if not (0x00c56600 <= v <= 0x00c567ff):
        continue
    fo=v-ptr_base
    if fo<0 or fo>=len(fw):
        lines.append(f'{hex(v)} -> out of range')
        continue
    seg=fw[fo:fo+512]
    lines.append(f'### handler {hex(v)} file_off {hex(fo)}')
    for insn in md.disasm(bytes(seg), v|1):
        mnem=insn.mnemonic.lower()
        if mnem in ('bl','blx'):
            # extract immediate target if present
            op=insn.op_str
            lines.append(f'0x{insn.address:08x}:\t{mnem}\t{op}')
    lines.append('')
out.write_text('\n'.join(lines))
print('wrote', out)
