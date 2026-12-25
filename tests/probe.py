"""Generate original upload fixtures. Device tests use a separate SD directory."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED, ZIP_STORED
import io, hashlib, random
path=Path('out')
f=io.BytesIO()
with ZipFile(f,'w',compression=ZIP_DEFLATED) as z:
    z.writestr('mimetype','application/epub+zip',compress_type=ZIP_STORED)
    z.writestr('META-INF/container.xml','<container><rootfiles><rootfile full-path="book.opf"/></rootfiles></container>')
    z.writestr('book.opf','''<package version="2.0" xmlns:dc="http://purl.org/dc/elements/1.1/"><metadata><dc:title>纸上的风</dc:title><dc:creator>XABC</dc:creator><dc:language>zh</dc:language></metadata><manifest><item id="a" href="wind.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="a"/></spine></package>''')
    z.writestr('wind.xhtml','''<html xmlns="http://www.w3.org/1999/xhtml"><head><title>纸上的风</title></head><body><h1>风来</h1><p>小舟横在水面。风翻过一页，岸上多了一行树。</p></body></html>''')
    z.writestr('test.bin',random.Random(57).randbytes(256*1024),compress_type=ZIP_STORED)
data=f.getvalue()
name='纸上的风-'+hashlib.sha256(data).hexdigest()[:10]+'.epub'
(path/'probe.epub').write_bytes(data)
(path/'probe.name').write_text(name)
(path/'probe.h').write_text('constexpr char testShelfPath[]="/sd/XABC-test-'+hashlib.sha256(data).hexdigest()[:16]+'";\n')

# Second, independent publication to verify resume across a re-ordered SD rescan.
with ZipFile(f,'r') as z, ZipFile(path/'companion.epub','w') as second:
    for item in z.namelist():
        if item=='test.bin':continue
        part=z.read(item).replace('纸上的风'.encode(),'风中的纸'.encode())
        second.writestr(item,part)

with ZipFile(path/'companion.epub') as z,ZipFile(path/'too-many.epub','w') as other:
    for item in z.namelist():
        itemref=b'<itemref idref="a"/>'
        other.writestr(item,z.read(item).replace(itemref,itemref*513))

# Optional maximum-size transfer for the device diagnostic firmware only.
import os
if os.environ.get("XABC_STRESS")=="ON":
    def large(padding):
        wire=io.BytesIO()
        with ZipFile(path/'companion.epub') as source,ZipFile(wire,'w') as test:
            for k in source.namelist():test.writestr(k,source.read(k))
            test.writestr('reserve.bin',bytes(padding),compress_type=ZIP_STORED)
        return wire.getvalue()
    stress=large(32*1024*1024-len(large(0)))
    assert len(stress)==32*1024*1024
    digest=hashlib.sha256(stress)
    name='风中的纸-'+digest.hexdigest()[:10]+'.epub'
    (path/'stress.epub').write_bytes(stress)
    (path/'stress.name').write_text(name)
