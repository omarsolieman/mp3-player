from pathlib import Path
p=Path('../outputs/strings_extracted.txt')
out=Path('../outputs/ui_string_hits.txt')
if not p.exists():
    raise SystemExit('strings_extracted.txt missing')
kw=['draw','btn','btnm','label','scr_process','btn_process','label_process','event_cb','input','key','press','touch','page_','lv_','lvgl','display','screen']
lines=p.read_text().splitlines()
hits=[]
for i,l in enumerate(lines):
    low=l.lower()
    for k in kw:
        if k in low:
            hits.append((i+1, l))
            break
out.write_text('\n'.join(f'{ln}:{txt}' for ln,txt in hits))
print('wrote', out, 'hits', len(hits))