from pathlib import Path
from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB

ptr_base=0x00c01588
fw=Path('../outputs/jointbees_smtlink_stock_2m_work.bin').read_bytes()
start=0x00c56000
end=0x00c57000
md=Cs(CS_ARCH_ARM, CS_MODE_THUMB)
md.detail=False
out=Path('../outputs/calls_0c5600_0c5700.txt')
lines=[]
for addr in range(start, end, 0x1000):
    fo=addr - ptr_base
    if fo<0 or fo>=len(fw):
        continue
    seg=fw[fo:fo+0x1000]
    for insn in md.disasm(bytes(seg), addr|1):
        if insn.mnemonic.lower() in ('bl','blx'):
            lines.append(f'0x{insn.address:08x}: {insn.mnemonic}\t{insn.op_str}')

out.write_text('\n'.join(lines))
print('wrote', out, 'entries', len(lines))
