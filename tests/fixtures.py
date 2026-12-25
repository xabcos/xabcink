"""Write the three original stories as EPUBs for cross-renderer comparisons."""
from html import escape
from pathlib import Path
from runpy import run_path
import subprocess
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED


def write_book(path, title, author, chapters):
    refs = ''.join(f'<item id="c{i}" href="c{i}.xhtml" media-type="application/xhtml+xml"/>'
                   for i in range(len(chapters)))
    spine = ''.join(f'<itemref idref="c{i}"/>' for i in range(len(chapters)))
    with ZipFile(path, 'w', compression=ZIP_DEFLATED) as z:
        z.writestr('META-INF/container.xml',
                   '<container><rootfiles><rootfile full-path="content.opf"/></rootfiles></container>')
        z.writestr('content.opf', f'<package><metadata><title>{escape(title)}</title>'
                   f'<creator>{escape(author)}</creator></metadata><manifest>{refs}</manifest>'
                   f'<spine>{spine}</spine></package>')
        for i, (name, text) in enumerate(chapters):
            paragraphs = ''.join(f'<p>{escape(p)}</p>' for p in text.splitlines())
            z.writestr(f'c{i}.xhtml', f'<html><body><h1>{escape(name)}</h1>{paragraphs}</body></html>')


with tempfile.TemporaryDirectory(dir='out') as folder:
    for n, book in enumerate(run_path('tools/demo.py')['books']):
        write_book(Path(folder) / f'{n + 1}.epub', *book)
    subprocess.run(['tools/parity.sh', folder, 'out/sample.xb'], check=True)
