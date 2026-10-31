"""Name functions after the lv_*/_lv_* function-name string they reference (LV_LOG/LV_ASSERT __func__).

A function is named only when exactly one such name string is referenced from inside it,
so helpers that log on behalf of a caller are left alone. Writes ghidra/../sdk/syms/lvgl_auto.txt.
"""
import os, re, sys
os.environ.setdefault("JAVA_HOME", os.path.expanduser("~/.local/opt/jdk25"))
os.environ.setdefault("GHIDRA_INSTALL_DIR", os.path.expanduser("~/.local/opt/ghidra"))
HERE = os.path.dirname(os.path.abspath(__file__))
import pyghidra
pyghidra.start()
from ghidra.base.project import GhidraProject
from ghidra.program.model.symbol import SourceType

proj = GhidraProject.openProject(os.path.abspath(os.path.join(HERE, "..", "ghidra")), "yp3", False)
prog = proj.openProgram("/", proj.getRootFolder().getFiles()[0].getName(), False)
listing, fm, refs = prog.getListing(), prog.getFunctionManager(), prog.getReferenceManager()
NAME = re.compile(r"^_?lv_[a-z0-9_]+$")

per_func = {}
for d in listing.getDefinedData(True):
    v = d.getValue()
    if not (isinstance(v, str) and NAME.match(v)):
        continue
    for r in refs.getReferencesTo(d.getAddress()):
        f = fm.getFunctionContaining(r.getFromAddress())
        if f:
            per_func.setdefault(f.getEntryPoint(), set()).add(v)

tx = prog.startTransaction("autoname")
out, taken = [], set()
for ep, names in sorted(per_func.items(), key=lambda kv: kv[0].getOffset()):
    if len(names) != 1:
        continue
    n = next(iter(names))
    if n in taken:
        continue
    taken.add(n)
    fm.getFunctionAt(ep).setName(n, SourceType.ANALYSIS)
    out.append((n, ep.getOffset()))
prog.endTransaction(tx, True)
proj.save(prog)
proj.close()

os.makedirs(os.path.join(HERE, "..", "sdk", "syms"), exist_ok=True)
with open(os.path.join(HERE, "..", "sdk", "syms", "lvgl_auto.txt"), "w") as fh:
    for n, a in sorted(out):
        fh.write(f"{n} 0x{a:08x}\n")
print(len(out), "functions named;", len(per_func) - len(out), "ambiguous skipped")
