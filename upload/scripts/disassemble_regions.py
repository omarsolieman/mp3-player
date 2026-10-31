#!/usr/bin/env python3
import sys
import os
import subprocess

def ensure_capstone():
    try:
        import capstone
        return True
    except Exception:
        print('Capstone not found; attempting pip install capstone')
        subprocess.check_call([sys.executable, '-m', 'pip', 'install', 'capstone'], stdout=subprocess.DEVNULL)
        try:
            import capstone
            return True
        except Exception:
            return False

def disasm_file(binpath, regions, outdir):
    import capstone
    from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB
    data = open(binpath,'rb').read()
    os.makedirs(outdir, exist_ok=True)
    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
    md.detail = False
    for off, size in regions:
        code = data[off:off+size]
        fname = os.path.join(outdir, f'disasm_0x{off:08x}.txt')
        with open(fname,'w', encoding='utf-8') as f:
            f.write(f'; Disassembly of firmware at file offset 0x{off:08x}, size {size}\n')
            addr = off
            for i in md.disasm(code, addr):
                f.write("%08x:\t%-8s\t%s\n" % (i.address, i.mnemonic, i.op_str))
        print('Wrote', fname)

if __name__ == '__main__':
    if len(sys.argv) < 2:
        print('Usage: disassemble_regions.py <firmware.bin>')
        sys.exit(1)
    binpath = sys.argv[1]
    ok = ensure_capstone()
    if not ok:
        print('Could not install capstone; aborting')
        sys.exit(2)
    # regions to disassemble (offset, size)
    regions = [ (0x1000, 0x2000), (0x8000, 0x2000), (0x54000, 0x1000), (0x1fc000, 0x1000) ]
    outdir = os.path.join('outputs', 'disasm')
    disasm_file(binpath, regions, outdir)
