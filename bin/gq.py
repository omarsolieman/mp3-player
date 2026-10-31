"""gq: one-shot Ghidra queries against the YP3 firmware project.

Usage: gq [--project DIR/NAME.gpr] CMD [ARGS] [; CMD ARGS ...]
Commands (addresses are hex, e.g. c558ac):
  decomp ADDR            decompile the function containing ADDR
  dis ADDR [N]           disassemble N instructions (default 30)
  xrefs ADDR             references to ADDR (with the calling function)
  str REGEX [MAX]        defined strings matching REGEX, with their xrefs
  func ADDR              function name/range/signature containing ADDR
  callers ADDR           functions that call the function at ADDR
  calls ADDR             functions called by the function at ADDR
  bytes ADDR N           hex dump N bytes
  rename ADDR NAME       rename function at ADDR (saved)
Several commands can be chained with ' ; '.
The JVM takes ~15 s to start, so batch queries.
"""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
os.environ.setdefault("JAVA_HOME", os.path.expanduser("~/.local/opt/jdk25"))
os.environ.setdefault("GHIDRA_INSTALL_DIR", os.path.expanduser("~/.local/opt/ghidra"))

args = sys.argv[1:]
gpr = os.path.join(HERE, "..", "ghidra", "yp3.gpr")
if args and args[0] == "--project":
    gpr, args = args[1], args[2:]
cmds = [c.split() for c in " ".join(args).split(" ; ") if c.strip()]
if not cmds:
    print(__doc__); sys.exit(1)

import pyghidra
pyghidra.start()
from ghidra.base.project import GhidraProject
from ghidra.app.decompiler import DecompInterface
from ghidra.util.task import ConsoleTaskMonitor
from ghidra.program.model.listing import CodeUnit

gpr = os.path.abspath(gpr)
proj = GhidraProject.openProject(os.path.dirname(gpr), os.path.basename(gpr)[:-4], False)
prog = proj.openProgram("/", proj.getRootFolder().getFiles()[0].getName(), False)
af, listing, fm = prog.getAddressFactory(), prog.getListing(), prog.getFunctionManager()
refs = prog.getReferenceManager()
mon = ConsoleTaskMonitor()
A = lambda s: af.getAddress(s if s.startswith("0x") else "0x" + s)
tx = prog.startTransaction("gq")
dirty = False

def fname(addr):
    f = fm.getFunctionContaining(addr)
    return f"{f.getName()}@{f.getEntryPoint()}" if f else "?"

dec = None
def decomp(a):
    global dec
    if dec is None:
        dec = DecompInterface(); dec.openProgram(prog)
    f = fm.getFunctionContaining(A(a))
    if not f: print("no function at", a); return
    r = dec.decompileFunction(f, 60, mon)
    print(r.getDecompiledFunction().getC() if r.decompileCompleted() else r.getErrorMessage())

def dis(a, n="30"):
    ins = listing.getInstructionAt(A(a)) or listing.getInstructionAfter(A(a))
    for _ in range(int(n)):
        if not ins: break
        print(f"{ins.getAddress()}  {ins}")
        ins = ins.getNext()

def xrefs(a):
    for r in refs.getReferencesTo(A(a)):
        print(f"{r.getFromAddress()}  {r.getReferenceType()}  in {fname(r.getFromAddress())}")

def strs(rx, mx="40"):
    pat, n = re.compile(rx), 0
    for d in listing.getDefinedData(True):
        v = d.getValue()
        if isinstance(v, str) and pat.search(v):
            xs = [f"{r.getFromAddress()}({fname(r.getFromAddress())})" for r in refs.getReferencesTo(d.getAddress())]
            print(f"{d.getAddress()}  {v[:70]!r}  <- {' '.join(xs[:6])}")
            n += 1
            if n >= int(mx): break

def func(a):
    f = fm.getFunctionContaining(A(a))
    print(f"{f.getName()} {f.getBody().getMinAddress()}-{f.getBody().getMaxAddress()} {f.getSignature()}" if f else "none")

def callers(a):
    f = fm.getFunctionContaining(A(a))
    for c in f.getCallingFunctions(mon): print(f"{c.getEntryPoint()}  {c.getName()}")

def calls(a):
    f = fm.getFunctionContaining(A(a))
    for c in f.getCalledFunctions(mon): print(f"{c.getEntryPoint()}  {c.getName()}")

def hexdump(a, n):
    base = A(a); n = int(n, 0)
    b = bytes((x & 0xff) for x in prog.getMemory().getBytes(base, bytearray(n)) or []) if False else None
    import jpype
    buf = jpype.JArray(jpype.JByte)(n)
    prog.getMemory().getBytes(base, buf)
    data = bytes((x & 0xff) for x in buf)
    for i in range(0, n, 16):
        print(f"{base.add(i)}  {data[i:i+16].hex(' ')}  {''.join(chr(c) if 32 <= c < 127 else '.' for c in data[i:i+16])}")

def rename(a, name):
    global dirty
    from ghidra.program.model.symbol import SourceType
    f = fm.getFunctionContaining(A(a))
    f.setName(name, SourceType.USER_DEFINED); dirty = True; print("renamed", f.getEntryPoint(), name)

table = dict(decomp=decomp, dis=dis, xrefs=xrefs, str=strs, func=func, callers=callers,
             calls=calls, bytes=hexdump, rename=rename)
try:
    for c in cmds:
        print(f"=== {' '.join(c)}")
        try: table[c[0]](*c[1:])
        except Exception as e: print("error:", e)
finally:
    prog.endTransaction(tx, True)
    if dirty: proj.save(prog)
    proj.close()
