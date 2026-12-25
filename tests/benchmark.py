"""Build three original, redistributable timing fixtures from the demo."""
import io
from pathlib import Path
import random
import runpy
from zipfile import ZipFile, ZIP_DEFLATED, ZIP_STORED

out = Path("out")
folder = out / "bench-fixtures"
folder.mkdir(mode=0o700, exist_ok=True)
demo = runpy.run_path("tools/demo.py")["books"]
lines = [s for book in demo for chapter in book[2] for s in chapter[1].splitlines() if s]


def volume(i):
    rng = random.Random(500 + i)
    paragraphs = "".join("<p>" + rng.choice(lines) + "</p>" for _ in range(700))
    raw = ("<html><body><h1>纸上的风</h1>" + paragraphs + "</body></html>").encode()

    def encode(padding):
        stream = io.BytesIO()
        with ZipFile(out / "probe.epub") as probe, ZipFile(stream, "w", compression=ZIP_DEFLATED) as z:
            for name in probe.namelist():
                if name == "test.bin":
                    continue
                body = probe.read(name).replace("纸上的风".encode(), f"纸上的风 {i + 1}".encode())
                z.writestr(name, raw if name == "wind.xhtml" else body)
            z.writestr("reserve.bin", bytes(padding), compress_type=ZIP_STORED)
        return stream.getvalue()

    data = encode(0)
    return encode(1024 * 1024 - len(data)) if i == 0 else data


for index in range(3):
    (folder / f"XabcPerf-{index}.epub").write_bytes(volume(index))
