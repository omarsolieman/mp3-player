import re
from pathlib import Path
dis=Path(__file__).parents[1].joinpath('outputs','outputs','disasm','disasm_0x00054000.txt').read_text()
binp=Path(__file__).parents[1].joinpath('outputs','jointbees_smtlink_stock_2m_work.bin').read_bytes()

def u32_at(addr):
    return int.from_bytes(binp[addr:addr+4],'little')

lines=dis.splitlines()
for ln in lines:
    m=re.search(r'([0-9a-f]{8}):\s+ldr\s+\w+, \[pc, #0x([0-9a-f]+)\]', ln)
    if m:
        instr_off=int(m.group(1),16)
        offset=int(m.group(2),16)
        # PC is instr_off+4
        literal_addr=instr_off+4+offset
        # also ensure within file
        if literal_addr < len(binp):
            # sample first 8 words
            vals=[u32_at(literal_addr+i*4) for i in range(8)]
            kind='mixed'
            svals=[]
            for v in vals:
                if 0x00C00000 <= (v & 0x00FFFFFF) <= 0x00CFFFFF:
                    if v & 1:
                        svals.append(f'CODE(0x{v:08x})')
                    else:
                        svals.append(f'STR(0x{v:08x})')
                else:
                    svals.append(f'0x{v:08x}')
            print(f'instr 0x{instr_off:08x} pool@0x{literal_addr:08x} -> {", ".join(svals)}')
