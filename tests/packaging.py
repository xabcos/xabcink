"""Negative checks for a real build. Never mutate the installer or the board."""
from pathlib import Path
import gzip
from tempfile import TemporaryDirectory
import sys
from unittest.mock import patch
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from package import FW, PARTS, verify_build
from check_source import check_file, check_site, check_site_file
from release import public_book


def rejected(fn, *args):
    try:
        fn(*args)
    except (AssertionError, ValueError):
        return
    raise AssertionError("Invalid distribution input was accepted")


for path in ("pages/index.html", "out/private.xb", "docs/book.epub", "tools/flash.bin",
             "src/.env", "tests/private.zip", "docs/serial.log", "../data.md"):
    rejected(check_file, path, b"test")
rejected(check_file, "tests/story.py", b"xsk_" + b"1" * 64)
rejected(check_file, "docs/test.md", b"/" + b"Users/" + b"reader/Documents/")
assert not check_site(set())
rejected(check_site, {"pages/index.html"})
rejected(check_site, {"tests/pages.py"})
for codec in ("ascii", "utf-16le"):
    marker = ("xsk_" + "a" * 64).encode(codec)
    rejected(check_site_file, "pages/assets/collection.gz", gzip.compress(marker))
with TemporaryDirectory() as folder:
    sample = Path(folder, "sample.xb")
    sample.write_bytes(Path("out/sample.xb").read_bytes())
    sample.with_name("system.xb").write_bytes(sample.read_bytes())
    rejected(public_book, sample)
files = {part: (FW / part).read_bytes() for part in PARTS}
verify_build(files)
for part, data in files.items():
    altered = data[:3] + bytes([data[3] ^ 1]) + data[4:]
    rejected(verify_build, {**files, part: altered})
read = Path.read_text


def diagnostic(path, *args, **kwargs):
    if path.name == "CMakeCache.txt":
        return "XABC_TEST:BOOL=ON\n"
    return read(path, *args, **kwargs)


with patch.object(Path, "read_text", diagnostic):
    rejected(verify_build, files)
print("Damaged images, wrong layout, diagnostic mode and private inputs rejected")
