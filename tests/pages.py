"""Check the deployable static tree and package boundaries without a network."""
from html.parser import HTMLParser
from pathlib import Path
from base64 import b64encode
from hashlib import sha256
from gzip import decompress
from struct import unpack_from
from urllib.parse import urlsplit

import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from check_source import SITE_FILES as allowed

root=Path('pages')
actual={str(p.relative_to(root)) for p in root.rglob('*') if p.is_file()}
assert allowed==actual,sorted(allowed^actual)
assert not any(p.is_symlink() for p in root.rglob('*'))
repo='https://github.com/xabcos/xabcink'
class Links(HTMLParser):
    def handle_starttag(self,tag,attrs):
        for k,value in attrs:
            if k not in ('src','href') or not value:continue
            url=urlsplit(value)
            if tag=='a' and k=='href' and value==repo:continue
            if url.scheme:
                assert url.scheme=='https' and url.hostname in ('xabcink.com','store.xabclabs.com','xabclabs.com'),value
            elif url.path:
                path=root/url.path.lstrip('/')
                assert (path/'index.html' if path.is_dir() else path).is_file(),value

for page in root.rglob('*.html'):
    Links().feed(page.read_text())
index=(root/'index.html').read_text()
assert index.count('href="'+repo+'"')==1
toolbar=index.split('<div class="tools">')[1].split('</div>')[0]
assert toolbar.index('id="lang"')<toolbar.index(repo)<toolbar.index('id="theme"')
assert 'aria-label="GitHub"' in toolbar and 'title="GitHub"' in toolbar
early=index.split('<script>')[1].split('</script>')[0]
digest=b64encode(sha256(early.encode()).digest()).decode()
assert "'sha256-"+digest+"'" in (root/'_headers').read_text()
assert '\n/\n  Cache-Control: public, max-age=0, must-revalidate, no-transform' in (root/'_headers').read_text()
assert index.index('data-dark')<index.index('rel="stylesheet"')
assert '<h1>XABCInk</h1>' in index and 'XABCBook' not in index
assert 'ESP32-S3' in index and '仅支持' not in index and 'Only Seeed' not in index
assert index.count('href="https://store.xabclabs.com/products/xabcink"')==3
assert '© XABCInk · <a href="https://xabclabs.com/about/" data-en-href="https://xabclabs.com/en/about/">XABC Labs</a>' in index
js=(root/'assets/ink.js').read_text()
assert "credentials:'omit'" in js and "https://store.xabclabs.com/api/products/xabcink" in js
assert 'xabcbook' not in js.lower() and "p?.sku!=='xabcink'" in js
assert 'https://xabcink.com/assets/book.jpg?v=0.9.1' in index
assert 'Authorization' not in js and 'xsk_' not in js and 'xio_' not in js
assert '/try/' not in index+(root/'sitemap.xml').read_text() and 'data-screen' not in index
assert index.count('<canvas ')==1 and 'id="paper"' in index
device=index.split('<div class="reader">')[1].split('<div class="caption">')[0]
assert device.count('<button ')==1 and 'id="power"' in device and '<svg' not in device
assert 'frame-ancestors' in (root/'_headers').read_text() and "connect-src 'self'" in (root/'_headers').read_text()
# Different versions of LLVM may emit different but equivalent WASM.
if '--published' not in sys.argv:
    assert (root/'assets/reader.wasm').read_bytes()==Path('out/reader.wasm').read_bytes()
assert 'id="books"' in index and '阿米' in index
def record(data,idx):
    key,name,by,count,table=unpack_from('<5I',data,48+idx*20)
    def text(offset):
        end=offset
        while data[end:end+2]!=b'\0\0' and end<len(data):end+=2
        return data[offset:end].decode('utf-16le')
    return key,text(name),text(by),[tuple(map(text,unpack_from('<II',data,table+i*12))) for i in range(count)]
orig=Path('out/sample.xb').read_bytes()
library=decompress((root/'assets/collection.gz').read_bytes())
shelf=decompress((root/'assets/shelf.gz').read_bytes())
for data in (shelf,library):
    assert unpack_from('<4sII',data)==(b'XBL3',len(data),6)
    assert unpack_from('<I',data,44)==(4,)
    for i in range(3):assert record(data,i)==record(orig,i)
for i,(title,n) in enumerate([('阿米，星星的孩子',17),('阿米II,宇宙之心',24),('阿米III,爱的文明',13)],3):
    key,name,author,chapters=record(library,i)
    assert (name,author,len(chapters))==(title,'Enrique Barrios',n)
    assert record(shelf,i)==(key,name,author,chapters[:2])
    assert chapters[0]==('封面','\ufffc') and chapters[2][0]=='目录'
offline=Path('out/xabcink.html').read_text()
for name in ('device.css','reader.js'):
    assert (root/'assets'/name).read_text().rstrip() in offline
for family in ('Noto CJK','霞鹜文楷'):
    assert family in (root/'assets/fonts.txt').read_text()
print('PASS Pages allowlist, links, public checkout, single power key, shared preview and sample pack')
