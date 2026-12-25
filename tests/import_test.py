"""Test the embedded importer against an independent EPUB parser using synthetic books."""
import os,subprocess,sys,struct,tempfile,zipfile
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
# Compare the SD importer with a separate XML tree walk. Keep image positions
# and the reading order of the original spine, including its navigation entry.
def reference(path):
    from xml.etree import ElementTree as ET
    from urllib.parse import unquote
    import posixpath
    from books import clean
    def tag(node):return node.tag.split('}')[-1]
    def resolve(origin,name):
        return posixpath.normpath(posixpath.join(posixpath.dirname(origin),unquote(name.split('#')[0])))
    with zipfile.ZipFile(path) as z:
        root=ET.fromstring(z.read('META-INF/container.xml')).find('.//{*}rootfile').get('full-path')
        opf=ET.fromstring(z.read(root))
        manifest={n.get('id'):n for n in opf.findall('.//{*}manifest/{*}item')}
        labels={}
        for item in manifest.values():
            if item.get('media-type')!='application/x-dtbncx+xml':continue
            nav=resolve(root,item.get('href'))
            for e in ET.fromstring(z.read(nav)).findall('.//{*}navPoint'):
                content=e.find('{*}content')
                if content is not None:
                    labels.setdefault(resolve(nav,content.get('src')),clean(e.findtext('{*}navLabel/{*}text','')))
        out=[]
        for ref in opf.findall('.//{*}spine/{*}itemref'):
            item=manifest[ref.get('idref')]
            if item.get('media-type') not in ('text/html','application/xhtml+xml'):continue
            name=resolve(root,item.get('href'))
            body=ET.fromstring(z.read(name)).find('.//{*}body')
            lines=[];text=[];head=''
            def flush():
                s=clean(''.join(text))
                if s:lines.append(s)
                text.clear()
            def walk(node):
                nonlocal head
                t=tag(node)
                if t in ('style','script'):return
                if t in ('img','image','object'):
                    text.append(chr(0xfffc));return
                title=t in ('h1','h2','h3','h4','h5','h6')
                block=title or t in ('p','li','div','section','blockquote','br','tr','dd','dt','pre','figcaption')
                if block:flush()
                if title and not lines and not head:
                    for br in node.findall('.//{*}br'):br.tail=' '+(br.tail or '')
                    s=clean(''.join(node.itertext()))
                    if len(s)<=128:head=s;return
                text.append(node.text or '')
                for child in node:
                    walk(child);text.append(child.tail or '')
                if t in ('td','th'):text.append(' ')
                if block:flush()
            walk(body);flush()
            if not lines and head:lines,head=[head],''
            if lines:out.append((head or labels.get(name) or '第 %d 节'%(len(out)+1),'\n'.join(lines)))
        return clean(opf.findtext('.//{*}title')),clean(opf.findtext('.//{*}creator','佚名')),out

def read(filename):
    data=Path(filename).read_bytes()
    def v(offset):return struct.unpack_from('<I',data,offset)[0]
    def string(offset):
        end=offset
        while end<len(data) and data[end:end+2]!=b'\0\0':end+=2
        return data[offset:end].decode('utf-16-le')
    library=[]
    for b in range(v(8)):
        p=48+b*20
        chapters=[]
        for i in range(v(p+12)):
            c=v(p+16)+12*i
            chapters.append((string(v(c)),string(v(c+4))))
        library.append((string(v(p+4)),string(v(p+8)),chapters))
    return library

def check(directory,skip=0):
    result=Path(tmp)/'imported.xb'
    output=subprocess.check_output(['out/import',directory,result],text=True)
    print(output,end='')
    assert f'{skip} skipped' in output
    imported=read(result)
    original=[reference(p) for p in Path(directory).glob('*.epub') if p.name!='bad.epub']
    assert sorted(imported)==sorted(original)
    print('All titles, authors, chapter names and bodies match')

def fixture(path,compression):
    with zipfile.ZipFile(path,'w',compression=compression) as z:
        z.writestr('META-INF/container.xml','<container><rootfiles><rootfile full-path="O/content.opf"/></rootfiles></container>')
        z.writestr('O/content.opf','''<package xmlns:dc="http://purl.org/dc/elements/1.1/">
        <metadata><dc:title>离岸 &amp; 回声</dc:title><dc:creator>季风</dc:creator></metadata>
        <manifest><item id="t" href="a%20b.html" media-type="application/xhtml+xml"/>
        <item id="v" href="cover.html" media-type="application/xhtml+xml"/>
        <item id="later" href="later.html" media-type="application/xhtml+xml"/></manifest>
        <spine><itemref idref="v"/><itemref idref="later"/><itemref idref="t"/></spine></package>''')
        z.writestr('O/cover.html','<html><body><img src="cover.png"/></body></html>')
        z.writestr('O/a b.html','<html><body><h3>尾声</h3><p>天亮了。&amp; &#x5c71;</p><script>test</script></body></html>')
        z.writestr('O/later.html','<html><body><h2>初见<br/>风</h2><p>风从<span>远处</span>吹来。</p><p>启航！</p></body></html>')

with tempfile.TemporaryDirectory(dir='out') as tmp:
    root=Path(tmp)/'Books';root.mkdir()
    if len(sys.argv)>1:
        for p in sys.argv[1:]:
            path=Path(p).resolve()
            (root/path.name).symlink_to(path)
        check(root)
    else:
        fixture(root/'甲.epub',zipfile.ZIP_DEFLATED)
        fixture(root/'乙.epub',zipfile.ZIP_STORED)
        (root/'bad.epub').write_bytes(b'not an EPUB')
        check(root,1)

if len(sys.argv) == 1:
    with tempfile.TemporaryDirectory(dir='out') as tmp:
        with zipfile.ZipFile(Path(tmp)/'test.epub','w',compression=zipfile.ZIP_DEFLATED) as z:
            z.writestr('META-INF/container.xml','<container><rootfile full-path="O/package.opf"/></container>')
            z.writestr('O/package.opf','''<package><metadata><title>远航</title></metadata><manifest>
              <item id="nav" properties="nav" href="Nav/toc.xhtml" media-type="application/xhtml+xml"/>
              <item id="cover" href="c.xhtml" media-type="application/xhtml+xml"/>
              <item id="a" href="a.xhtml" media-type="application/xhtml+xml"/>
              <item id="b" href="Nav/b.xhtml" media-type="application/xhtml+xml"/></manifest>
              <spine><itemref idref="cover"/><itemref idref="a"/><itemref idref="cover"/>
              <itemref idref="b"/><itemref idref="cover"/></spine></package>''')
            z.writestr('O/Nav/toc.xhtml','''<html><body><nav epub:type="toc"><ol>
                <li><a href="../a.xhtml#start">初见</a></li>
                <li><a href="./b.xhtml"><span>尾声</span></a></li></ol></nav></body></html>''')
            z.writestr('O/c.xhtml','<html><body><img src="cover.png"/></body></html>')
            z.writestr('O/a.xhtml','<html><body><p>夜里有风。</p></body></html>')
            z.writestr('O/Nav/b.xhtml','<html><body><p>天亮了。</p></body></html>')
            # Indexed PNG, with real compressed pixel data and a transparent entry.
            def chunk(t,data):
                import zlib
                return struct.pack('>I',len(data))+t+data+struct.pack('>I',zlib.crc32(t+data))
            import zlib
            png=bytes.fromhex('89504e470d0a1a0a')+chunk(b'IHDR',struct.pack('>IIBBBBB',2,2,8,3,0,0,0))
            png+=chunk(b'PLTE',bytes.fromhex('000000ffffff'))+chunk(b'tRNS',bytes([255,0]))
            png+=chunk(b'IDAT',zlib.compress(bytes([0,0,1,0,1,0])))+chunk(b'IEND',b'')
            z.writestr('O/cover.png',png,compress_type=zipfile.ZIP_DEFLATED)
        subprocess.run(['out/spine',tmp],check=True)

    # Exercise both the old and new spine numbering, as well as native images.
    with tempfile.TemporaryDirectory(dir='out') as tmp:
        with zipfile.ZipFile(Path(tmp)/'art.epub','w') as z:
            z.writestr('META-INF/container.xml','<container><rootfile full-path="O/package.opf"/></container>')
            types = ['application/xhtml+xml'] * 4 + ['image/png','image/svg+xml','image/gif',
                                                     'image/svg+xml','application/xhtml+xml','application/xhtml+xml']
            types += ['application/xhtml+xml', 'image/png']
            names = ['toc.html','title.html','body.html','last.html','cover.png','wrap.svg',
                     'dot.gif','vector.svg','missing.html','inline.html','mixed.html','large.png']
            items = ''.join(f'<item id="s{i}" href="{n}" media-type="{t}"'+
                            (' properties="nav"' if i == 0 else '')+'/>' for i,(n,t) in enumerate(zip(names,types)))
            refs = ''.join(f'<itemref idref="s{i}"'+(' linear="no"' if i==8 else '')+'/>' for i in range(len(names)))
            z.writestr('O/package.opf','<package><metadata><title>图册</title></metadata><manifest>'+
                       items+'</manifest><spine>'+refs+'</spine></package>')
            z.writestr('O/toc.html','<html><body><nav><a href="last.html">'+'目'*512+'</a></nav></body></html>')
            z.writestr('O/title.html','<html><body><h1>图一</h1><img src="cover.png"/></body></html>')
            z.writestr('O/body.html','<html><body><p>甲</p><pre>乙 </pre> <pre>丙</pre><img src="cover.png"/>丁 戊</body></html>')
            z.writestr('O/last.html','<html><body>长目录标签下的正文。</body></html>')
            z.writestr('O/cover.png',png)
            z.writestr('O/wrap.svg','<svg xmlns:xlink="http://www.w3.org/1999/xlink"><image xlink:href="cover.png"/></svg>')
            z.writestr('O/dot.gif',bytes.fromhex('47494638396101000100800000000000ffffff2c00000000010001000002024401003b'))
            z.writestr('O/vector.svg','<svg><path d="M0 0L20 40"/></svg>')
            z.writestr('O/inline.html','<html><body>'+'文<img src="cover.png"/>'*12+'末</body></html>')
            def grayscale(w, h):
                header = struct.pack('>IIBBBBB', w, h, 8, 0, 0, 0, 0)
                rows = zlib.compress(bytes((w + 1) * h))
                return png[:8] + chunk(b'IHDR', header) + chunk(b'IDAT', rows) + chunk(b'IEND', b'')
            z.writestr('O/mixed.html','<html><body><p>前</p><img src="small.png"/><p>后</p></body></html>')
            z.writestr('O/small.png',grayscale(96, 48))
            z.writestr('O/large.png',grayscale(1200, 1600))
            z.writestr('O/missing.html','<html><body>前<img src="not-found.png" alt="原说明"/>后</body></html>')
        subprocess.run(['out/spine',tmp,'mixed'],check=True)
