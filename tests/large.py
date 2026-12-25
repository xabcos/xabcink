"""One EPUB over 128 MiB with over 3 MiB of actual text. Uses a temporary directory."""
from pathlib import Path
import random,subprocess,tempfile,zipfile
with tempfile.TemporaryDirectory(dir='out') as folder:
    root=Path(folder)
    books=root/'Books'
    books.mkdir()
    path=root/'source.epub'
    n=720
    with zipfile.ZipFile(path,'w',compression=zipfile.ZIP_DEFLATED) as z:
        z.writestr('META-INF/container.xml','<container><rootfiles><rootfile full-path="test.opf"/></rootfiles></container>')
        refs=''.join(f'<item id="c{i}" href="{i}.html" media-type="text/html"/>' for i in range(n))
        spine=''.join(f'<itemref idref="c{i}"/>' for i in range(n))
        z.writestr('test.opf','<package><metadata><title>远行</title></metadata><manifest>'+refs+'</manifest><spine>'+spine+'</spine></package>')
        gen=random.Random(42)
        for i in range(n):
            text=('小船向远处驶去，经过一座桥，又经过一座桥。'*230 if i<n-1 else
                  ''.join(chr(gen.randint(0x4e01,0x9f00)) for _ in range(240000)))
            if i == n-2:
                text = '风<br/>'*155000  # Over 8192 pages in one chapter.
            z.writestr(f'{i}.html',f'<html><body><h1>第{i+1}章</h1><p>{text}</p></body></html>')
        asset=zipfile.ZipInfo('unused.bin')
        asset.compress_type=zipfile.ZIP_STORED
        with z.open(asset,'w') as out:
            block=bytes(1024*1024)
            for _ in range(128):
                out.write(block)
    subprocess.run(['out/test-large',books,path],check=True)
