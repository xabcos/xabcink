"""Check the Git source tree and local documentation before distribution."""
from pathlib import Path, PurePosixPath
import gzip
import io
import os
import posixpath
import re
import struct
import subprocess
from release import scan

ROOT = Path(__file__).resolve().parents[1]
TOP = {
    ".clang-format", ".gitattributes", ".gitignore", "CMakeLists.txt", "LICENSE",
    "NOTICE", "partitions.csv", "sdkconfig.defaults",
}
EXTENSIONS = {
    ".github": {".yml", ".yaml", ".md"},
    "docs": {".md", ".txt", ".png"},
    "licenses": {".txt", ".md"},
    "main": {".txt", ".c", ".cpp", ".h", ".html"},
    "src": {".c", ".cpp", ".h", ".html", ".css", ".js"},
    "tests": {".h", ".cpp", ".py", ".swift", ".js", ".mjs"},
    "tools": {".cpp", ".mm", ".py", ".sh", ".sha256", ".mjs", ".swift"},
}


SITE_FILES = {
    'index.html', '404.html', '_headers', 'robots.txt', 'sitemap.xml', 'assets/ink.css',
    'assets/ink.js', 'assets/device.css', 'assets/book.jpg', 'assets/ink.svg', 'assets/read.png',
    'assets/reader.js', 'assets/reader.wasm', 'assets/shelf.gz', 'assets/collection.gz',
    'assets/inflate.js', 'assets/fonts.txt',
}


def check_site(names):
    expected = {"pages/" + asset for asset in SITE_FILES}
    website = {p for p in names if p.startswith("pages/")}
    helpers = {"tools/pages.mjs", "tests/pages.py", "tests/collection.mjs"}
    if not website and helpers.isdisjoint(names):
        return set()  # A firmware source archive excludes the entire site.
    unexpected = (website ^ expected) | (helpers - names)
    if unexpected:
        raise ValueError(f"Unexpected site contents: {sorted(unexpected)}")
    return website


def check_site_file(name, data):
    scan(data)
    if name.endswith(".gz"):
        # Limit inflation to the reader's pack size before examining plaintext.
        with gzip.GzipFile(fileobj=io.BytesIO(data)) as packed:
            body = packed.read(6 * 1024 * 1024 + 1)
        if len(body) > 6 * 1024 * 1024:
            raise ValueError(f"Oversize web library: {name}")
        scan(body)
        scan(body.replace(b"\0", b""))  # ASCII paths and tokens inside UTF-16LE book strings.


def check_file(name, data):
    path = PurePosixPath(name)
    if len(path.parts) == 1:
        allowed = name in TOP or path.suffix == ".md"
    else:
        allowed = path.suffix in EXTENSIONS.get(path.parts[0], set())
    if not allowed or ".." in path.parts or path.is_absolute():
        raise ValueError(f"Unexpected release file: {name}")
    scan(data)
    if path.suffix == ".png":
        if not data.startswith(b"\x89PNG\r\n\x1a\n") or struct.unpack(">II", data[16:24]) != (480, 800):
            raise ValueError(f"Expected a 480x800 reader screenshot: {name}")
    elif b"\0" in data:
        raise ValueError(f"Unexpected binary content: {name}")
    else:
        data.decode("utf-8")


def check_links(name, data, names):
    for link in re.findall(r'(?:\]\(|src=")([^)"\s]+)', data.decode()):
        if link.startswith(("https://", "http://", "#", "mailto:")):
            continue
        target = posixpath.normpath(posixpath.join(posixpath.dirname(name), link.split("#")[0]))
        if target not in names and not any(n.startswith(target + "/") for n in names):
            raise ValueError(f"Missing local link in {name}: {link}")


def source_files():
    if (ROOT / ".git").exists():
        tracked = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT)
        return {p.decode() for p in tracked.split(b"\0") if p}
    # A release archive is usable without Git, including after a local build.
    names = set()
    for base, dirs, files in os.walk(ROOT):
        dirs[:] = [d for d in dirs if d != "__pycache__" and
                   (Path(base) != ROOT or d not in {"out", "build", ".venv"})]
        names.update(str((Path(base) / f).relative_to(ROOT)) for f in files if f != ".DS_Store")
    return names


def main():
    names = source_files()
    required = {"README.md", "README.en.md", "LICENSE", "NOTICE", "docs/install.txt",
                "docs/install.en.md", "docs/build.md", "docs/verification.md", "CONTRIBUTING.md"}
    if required - names:
        raise ValueError("Missing files: " + ", ".join(sorted(required - names)))
    website = check_site(names)
    for name in sorted(names):
        path = ROOT / name
        if path.is_symlink() or not path.is_file() or ROOT not in path.resolve().parents:
            raise ValueError(f"Expected a tracked regular file: {name}")
        data = path.read_bytes()
        if name in website:
            check_site_file(name, data)
            continue
        check_file(name, data)
        if name.endswith(".md"):
            check_links(name, data, names)
    print(f"Checked {len(names) - len(website)} project files, {len(website)} site files and documentation links")


if __name__ == "__main__":
    main()
