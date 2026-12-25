"""Build the site's curated book collection from three explicitly selected EPUBs."""
from pathlib import Path
from zipfile import ZipFile
import gzip, hashlib, io, os, subprocess, sys
from books import Prose, epub, generate
from demo import books
from release import scan

# Only the exact editions selected for the website may enter the public library.
editions=[
    ('阿米，星星的孩子','d71aa27c04e2573a87e9e6e87dc92fabb16c5855828fb5e21b3dc75166946541',16),
    ('阿米II,宇宙之心','f93d6e56dc574ba987955f78e8d7e1e52b8a1e50ccab462183360b387dc3ac4d',23),
    ('阿米III,爱的文明','1486458d577b22c0d50714ffa888254a744713f76613792441df2a42a78657f4',12),
]

def collect(paths):
    if len(paths)!=len(editions):
        raise ValueError('Pass volumes I, II and III, in order')
    library=list(books)
    covers={}
    for path,(expected,digest,count) in zip(paths,editions):
        raw=path.read_bytes()
        if hashlib.sha256(raw).hexdigest()!=digest:
            raise ValueError('Unexpected EPUB for '+expected)
        title,author,chapters=epub(io.BytesIO(raw))
        assert title==expected and len(chapters)==count-1
        with ZipFile(io.BytesIO(raw)) as z:
            assert not z.testzip()
            covers[title]=subprocess.run(['out/cover'],input=z.read('OPS/images/cover.jpg'),
                                         check=True,stdout=subprocess.PIPE).stdout
            # Keep the authored table of contents as well as the interactive menu.
            contents=Prose()
            contents.feed(z.read('OPS/chapter1.html').decode('utf-8-sig'))
            contents.close()
            contents.flush()
            assert contents.lines[0]=='目录'
            chapters.insert(1,('目录','\n'.join(contents.lines[1:])))
        chapters.insert(0,('封面','\ufffc'))
        library.append((title,author,chapters))
    return library,covers

if __name__=='__main__':
    os.umask(0o077)
    subprocess.run(['bash','-eu','-c','source tools/native.sh'],check=True,
                   env={**os.environ, 'XABC_SANITIZE': 'OFF'})
    subprocess.run(['clang++','-arch','arm64','-std=c++17','-O3','-Isrc','tools/cover.cpp',
                    'out/illustration.o','-o','out/cover'],check=True)
    library,covers=collect([Path(p) for p in sys.argv[1:]])
    # The first transfer includes the original stories and real covers, ready to open.
    starter=list(books)+[(t,a,sections[:2]) for t,a,sections in library[len(books):]]
    for name,entries in [('shelf',starter),('collection',library)]:
        out=Path('out')/(name+'.xb')
        generate(entries,out,covers=covers)
        data=out.read_bytes()
        scan(data)
        print(name,'SHA-256',hashlib.sha256(data).hexdigest())
        with out.with_suffix('.gz').open('wb') as dest:
            with gzip.GzipFile(fileobj=dest,filename='',mode='wb',mtime=0) as archive:
                archive.write(data)
