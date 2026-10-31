from pathlib import Path
dd=Path(__file__).parents[1].joinpath('outputs','outputs','disasm')
out=[]
for p in dd.glob('*.txt'):
    txt=p.read_text(errors='ignore')
    if '54000' in txt:
        out.append(p.name)
    if '469dc' in txt:
        out.append(p.name+' (469dc)')
    if '0x00054000' in txt:
        out.append(p.name+' (0x00054000)')

print('Matches:',out)
