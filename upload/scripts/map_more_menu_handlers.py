from pathlib import Path
s=Path('../outputs/menu_struct_candidates.txt').read_text()
ptr_base=0x00c01588
pairs=[]
for l in s.splitlines():
    if '-> str:' in l:
        file_off=int(l.split('->')[0].strip(),16)
        sp=l.split('str:')[1].split()[0]
        hp=l.split('handler:')[1].split()[0]
        try:
            spv=int(sp,16)
            hpv=int(hp,16)
        except:
            continue
        pairs.append((file_off, spv, hpv))
# group by language block (0x00c54000..)
from collections import defaultdict
byblock=defaultdict(list)
for f,sval,hval in pairs:
    block=(sval & 0xfffff000)
    byblock[hex(block)].append((hex(f),hex(sval),hex(hval)))
out=Path('../outputs/menu_handler_map.json')
import json
out.write_text(json.dumps({k:v[:50] for k,v in byblock.items()}, indent=2))
print('wrote', out)
