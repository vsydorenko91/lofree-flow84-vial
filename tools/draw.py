"""Draw the installer illustration from the actual key widths in Vial."""
import json
from pathlib import Path
root = Path(__file__).resolve().parents[1]
rows = json.loads((root/'src/vial.json').read_text())['layouts']['keymap']
labels = ['esc F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 F11 F12 prt ins del',
          '~ 1 2 3 4 5 6 7 8 9 0 - + delete home', 'tab Q W E R T Y U I O P [ ] | end',
          'caps A S D F G H J K L : ” enter pg↑', 'shift Z X C V B N M , . / shift ↑ pg↓',
          'ctrl win alt • alt fn ctrl ← ↓ →']
out = ['''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1000 432" role="img" aria-label="Flow84 with Fn and the three Bluetooth slots highlighted">
<defs>
<linearGradient id="frame" x2="0" y2="1"><stop stop-color="#f8f6e9"/><stop offset="1" stop-color="#b9b8b2"/></linearGradient>
<linearGradient id="cap" x2=".2" y2="1"><stop stop-color="#fffef6"/><stop offset="1" stop-color="#eae6da"/></linearGradient>
</defs>
<rect x="17" y="34" width="966" height="382" rx="26" fill="#161925"/>
<rect x="17" y="19" width="966" height="386" rx="26" fill="url(#frame)" stroke="#85817a" stroke-width="2"/>
<rect x="32" y="34" width="936" height="356" rx="13" fill="#555355"/>
<g font-family="Arial,sans-serif" font-size="16" font-weight="600" text-anchor="middle">''']
for r, row in enumerate(rows):
    x, w, y = 36, 1, 38 + r*58
    names = iter(labels[r].split())
    for item in row:
        if isinstance(item,dict):
            w=item['w']
            continue
        name=next(names)
        face, ink = ('#ff733c','#251c15') if name in ('fn','1','2','3') else ('url(#cap)','#36353a')
        if name=='esc': face,ink='#2e3140','#fff'
        width=w*58-4
        out.append(f'<g transform="translate({x+2} {y+1})"><rect y="3" width="{width}" height="52" rx="8" fill="#a5a29b"/><rect width="{width}" height="49" rx="8" fill="{face}"/><text x="{width/2}" y="30" fill="{ink}">{name}</text></g>')
        x+=58*w
        w=1
    assert next(names,None) is None and x==964
out.append('</g></svg>')
(root/'web/flow84.svg').write_text('\n'.join(out)+'\n')
