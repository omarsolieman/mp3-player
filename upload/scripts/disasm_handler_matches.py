from pathlib import Path
try:
    from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB
    capstone_available=True
except Exception:
    capstone_available=False

ptr_base=0x00c01588
fw=Path('../outputs/jointbees_smtlink_stock_2m_work.bin').read_bytes()
matches_file=Path('../outputs/handler_run_matches.txt')
out=Path('../outputs/handler_matches_disasm.txt')
lines=[]
if not matches_file.exists():
    raise SystemExit('matches file missing')
for l in matches_file.read_text().splitlines():
    try:
        v=int(l.strip(),16)
    except:
        continue
    fo=v-ptr_base
    lines.append(f'### match {hex(v)} -> file offset {hex(fo)}')
    if fo<0 or fo>=len(fw):
        lines.append('OUT OF RANGE')
        lines.append('')
        continue
    seg=fw[fo:fo+256]
    if capstone_available:
        md=Cs(CS_ARCH_ARM, CS_MODE_THUMB)
        md.detail=False
        for i,(addr,byte) in enumerate(zip(range(v|1, v|1+len(seg)), seg)):
            pass
        # disassemble
        try:
            for insn in md.disasm(bytes(seg), v|1):
                lines.append(f"0x{insn.address:08x}:\t{insn.mnemonic}\t{insn.op_str}")
        except Exception as e:
            lines.append('disasm error: '+str(e))
    else:
        # fallback hex + ASCII
        hexs=' '.join(f"{b:02x}" for b in seg[:128])
        ascs=''.join(chr(b) if 32<=b<127 else '.' for b in seg[:128])
        lines.append(hexs)
        lines.append(ascs)
    lines.append('')
out.write_text('\n'.join(lines))
print('wrote', out)
