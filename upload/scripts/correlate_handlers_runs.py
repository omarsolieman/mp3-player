from pathlib import Path

menu=Path('../outputs/menu_struct_candidates.txt').read_text()
thumb=Path('../outputs/thumb_pointer_runs.txt').read_text()

# collect handler ptrs from menu candidates
handlers=set()
for l in menu.splitlines():
    if 'handler:' in l:
        try:
            h=l.split('handler:')[1].split()[0]
            handlers.add(int(h,16))
        except:
            pass

# collect pointer values from thumb runs
vals=set()
for l in thumb.splitlines():
    if '->' in l and 'Run at' not in l:
        try:
            v=l.split('->')[1].strip()
            vals.add(int(v,16))
        except:
            pass

matches=[]
for h in sorted(handlers):
    if h in vals:
        matches.append(h)

out=Path('../outputs/handler_run_matches.txt')
out.write_text('\n'.join(hex(x) for x in matches))
print('wrote', out, 'matches', len(matches))
