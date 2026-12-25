"""Fetch pinned build inputs into out/ without executing upstream installers."""
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
from pathlib import Path
from tempfile import NamedTemporaryFile
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
NOTO = "https://raw.githubusercontent.com/notofonts/noto-cjk/f8d157532fbfaeda587e826d4cd5b21a49186f7c"
STICKY = "https://raw.githubusercontent.com/Seeed-Projects/OSHW-reTerminal-Sticky/7b47ebec7148d90cd5e2374e9a30e41ecc1e879d"
FONTS = {
    "vendor/LXGWWenKai-Medium.ttf":
        "https://github.com/lxgw/LxgwWenKai/releases/download/v1.530/LXGWWenKai-Medium.ttf",
    "vendor/NotoSansSC-Regular.otf": f"{NOTO}/Sans/SubsetOTF/SC/NotoSansSC-Regular.otf",
    "vendor/NotoSerifSC-SemiBold.otf": f"{NOTO}/Serif/SubsetOTF/SC/NotoSerifSC-SemiBold.otf",
}


def fetch(entry):
    digest, name = entry
    path = ROOT / "out" / name
    if path.is_file() and sha256(path.read_bytes()).hexdigest() == digest:
        return
    url = FONTS.get(name) or STICKY + "/examples/esp-idf/" + name.split("/", 1)[1]
    path.parent.mkdir(parents=True, exist_ok=True)
    print("Fetching", name, flush=True)
    # Never keep a partial download in the cache. A failed fetch is safe to retry.
    with NamedTemporaryFile(dir=path.parent, delete=False) as output:
        temp = Path(output.name)
    try:
        subprocess.run(["curl", "-qfsSL", "--proto", "=https", "--retry", "3",
                        "--connect-timeout", "15", "--speed-time", "40", "--speed-limit", "128",
                        url, "-o", str(temp)], check=True)
        if sha256(temp.read_bytes()).hexdigest() != digest:
            raise ValueError("Digest mismatch for " + name)
        temp.replace(path)
    finally:
        temp.unlink(missing_ok=True)


if __name__ == "__main__":
    if sys.argv[1:] not in ([], ["--host"]):
        sys.exit("Usage: python3 tools/fetch.py [--host]")
    hashes = (ROOT / "tools" / "inputs.sha256").read_text().splitlines()
    items = [line.split("  ", 1) for line in hashes]
    if "--host" in sys.argv:
        items = [entry for entry in items if entry[1] in FONTS]
    with ThreadPoolExecutor(max_workers=5) as pool:
        list(pool.map(fetch, items))
