"""Generate a self-contained HTML copy of the release installer."""
from pathlib import Path
from base64 import b64encode
from hashlib import sha256
root = Path(__file__).resolve().parents[1]
def data(mime, content):
    return 'data:'+mime+';base64,'+b64encode(content).decode()
def read(name):
    return (root/'web'/name).read_text()

fw = (root/'out/flow84.bin').read_bytes()
js = read('install.js')
if sha256(fw).hexdigest() not in js:
    raise SystemExit('Firmware mismatch')
app = read('flasher-core.js').replace('export ', '')+'\n'+js.split('\n',1)[1]
uri = data('application/octet-stream',fw)
app = app.replace("fetch('flow84.bin',", "fetch('"+uri+"',")
css = read('style.css')
for font in ('manrope', 'plex'):
    asset = 'fonts/'+font+'.woff2'
    css = css.replace(asset, data('font/woff2', (root/'web'/asset).read_bytes()))
    css += '\n/* '+read('fonts/'+font+'.txt')+' */'
html = read('index.html').replace('<link rel="stylesheet" href="style.css">','<style>'+css+'</style>')
html = html.replace('<script type="module" src="install.js"></script>','<script type="module">'+app+'</script>')
html = html.replace('src="flow84.svg"', 'src="'+data('image/svg+xml', read('flow84.svg').encode())+'"')
html = html.replace('href="flow84.bin" download', 'href="'+uri+'" download="flow84.bin"')
html = html.replace('href="./"', 'href="#"')
(root/'out/flow84-installer.html').write_text(html)
