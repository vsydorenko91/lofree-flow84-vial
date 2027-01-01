"""Generate the website's shortcut preview from the Vial layout passed by draw.py."""
from pathlib import Path
from html import escape

KEYS = {'bt': ('1','2','3','4'), 'os': ('N','M'), 'nav': ('W','A','S','D'), 'light': ('F5','F6','←','→')}

def render(rows, labels):
    svg = ['''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1000 432">
<defs>
<linearGradient id="rail"><stop stop-color="#777884"/><stop offset=".04" stop-color="#b9bbc2"/><stop offset=".55" stop-color="#999ba5"/><stop offset=".96" stop-color="#747780"/><stop offset="1" stop-color="#535863"/></linearGradient>
<linearGradient id="metal" x2=".95" y2=".6"><stop stop-color="#f8f9fa"/><stop offset=".44" stop-color="#ccced2"/><stop offset=".7" stop-color="#eeeff0"/><stop offset="1" stop-color="#a8abb3"/></linearGradient>
<linearGradient id="rim" x2="0" y2="1"><stop stop-color="white" stop-opacity=".85"/><stop offset=".36" stop-color="white" stop-opacity=".05"/><stop offset=".85" stop-color="#242339" stop-opacity=".1"/><stop offset="1" stop-color="#242339" stop-opacity=".34"/></linearGradient>
<radialGradient id="dish" cx="65%" cy="80%" r="80%"><stop stop-color="white" stop-opacity=".25"/><stop offset=".75" stop-color="#293053" stop-opacity=".02"/><stop offset="1" stop-color="#1b1933" stop-opacity=".07"/></radialGradient>
<linearGradient id="edge" x2=".35" y2="1"><stop stop-color="#ffffff" stop-opacity=".95"/><stop offset="1" stop-color="#ffffff" stop-opacity=".12"/></linearGradient>
</defs>
<style>
#keys{--face:#f9f9f6;--mod:#c4c9d1;--ink:#272934;--blue:#314cff;font:500 16px Arial,sans-serif}
.dark:target ~ #keys{--face:#373a44;--mod:#22252d;--ink:#f7f7fa;--blue:#465ffa}
.dark:target ~ .metal{fill:#494b58;stroke:#626370}
.dark:target ~ .rail{fill:#191b25}
.key{color:var(--face);fill:var(--ink)}
.mod{color:var(--mod)}
.key .wall,.key .top{fill:currentColor}
.dark:target ~ #keys .rim{opacity:.42}
.dark:target ~ #keys .dish{opacity:.28}
.key .legend{font-size:13px;font-weight:600}
.key .letter{font-weight:600}
.fn,.bt{color:var(--blue);fill:white}
.mode:target ~ #keys .bt{color:var(--face);fill:var(--ink)}
.osMode:target ~ #keys .os,.navMode:target ~ #keys .nav,.lightMode:target ~ #keys .light{color:var(--blue);fill:white}
.key.fn .dish,.key.bt .dish,.mode:target ~ #keys .nav .dish,.mode:target ~ #keys .light .dish,.mode:target ~ #keys .os .dish{opacity:.25}
</style>''']
    for mode in KEYS:
        for dark in (True,False):
            svg.append(f'<g id="{mode}{"-dark" if dark else ""}" class="{mode}Mode {"mode" if mode!="bt" else ""} {"dark" if dark else ""}"/>')
    svg.append('''<rect class="rail" x="14" y="27" width="972" height="389" rx="22" fill="url(#rail)" stroke="#464953"/>
<rect class="metal" x="14" y="16" width="972" height="389" rx="22" fill="url(#metal)" stroke="#8e9098"/>
<rect x="16" y="18" width="968" height="385" rx="20" fill="none" stroke="url(#edge)" stroke-width="2"/>
<rect x="32" y="33" width="936" height="356" rx="11" fill="#22232e" stroke="#82838a" stroke-width="2"/>
<rect x="971" y="53" width="9" height="33" rx="4" fill="#272837"/>
<rect x="973" y="55" width="5" height="17" rx="2.5" fill="#d5fa61"/>
<g id="keys" text-anchor="middle">''')
    for r,row in enumerate(rows):
        x,w,y = 36,1,37+r*58
        names=iter(labels[r].split())
        for item in row:
            if isinstance(item,dict):
                w=item['w']
                continue
            name=next(names)
            mode=next((k for k,v in KEYS.items() if name in v),'')
            mod = 'mod' if (w!=1 and name!='•' or x>=906 or r==5 and name!='•' or r==0 and (name in ['esc','F5','F6','F7','F8','prt','ins','del']) or name in ('↑','↓','←','→')) else ''
            if name=='fn': mode='fn'
            width=w*58-2
            legend={'•':'','delete':'backspace','”':'"', 'pg↑':'pg up','pg↓':'pg dn'}.get(name,name)
            font='legend' if len(legend)>1 else 'letter'
            svg.append(f'''<g class="key {mod} {mode}" transform="translate({x+1} {y})">
<rect y="3" width="{width}" height="55" rx="9" fill="#11121b"/>
<rect class="wall" width="{width}" height="55.5" rx="9"/>
<rect class="rim" width="{width}" height="55.5" rx="9" fill="url(#rim)"/>
<rect class="top" x="2.7" y="1.5" width="{width-5.4}" height="48" rx="7.5"/>
<rect class="dish" x="2.7" y="1.5" width="{width-5.4}" height="48" rx="7.5" fill="url(#dish)" stroke="url(#edge)"/>
<text class="{font}" x="{width/2}" y="30">{escape(legend)}</text></g>''')
            x+=w*58
            w=1
        assert x==964 and next(names,None) is None
    svg.append('</g></svg>')
    return '\n'.join(svg)+'\n'
