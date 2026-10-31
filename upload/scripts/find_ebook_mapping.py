from pathlib import Path
s=Path('../outputs/menu_struct_candidates.txt').read_text()
ptr_base=0x00c01588
target_off=0x5432c
hits=[]
for l in s.splitlines():
    if '-> str:' in l:
        sp=l.split('str:')[1].split()[0]
        try:
            v=int(sp,16)
        except:
            continue
        file_off=v-ptr_base
        if file_off==target_off:
            hits.append(l)
print('hits',len(hits))
for h in hits:
    print(h)
# print some nearby entries with 0x00c543xx
print('\nNearby 0x00c543xx entries:')
for l in s.splitlines():
    if '-> str:' in l:
        sp=l.split('str:')[1].split()[0]
        try:
            v=int(sp,16)
        except:
            continue
        if 0x00c54300 <= v < 0x00c54400:
            print(hex(v), '-> file_off', hex(v-ptr_base), l)
