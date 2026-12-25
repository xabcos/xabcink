"""Verify a release build and emit a deterministic, allowlisted installer."""
from base64 import b64decode
from hashlib import sha256
from pathlib import Path
import json
import re
import zipfile
from release import public_book, scan, third_party

OUT = Path("out")
FW = OUT / "firmware"
PARTS = ("xabcink.bin", "bootloader/bootloader.bin", "partition_table/partition-table.bin",
         "ota_data_initial.bin", "flash_args")
LAYOUT = "bd0f7954aca2ef7d925ee21aaa1f3dc8822d1d6ce5cbbd26a135e5886bfff6ce"
CONFIG = {
    "IDF_TARGET": "esp32s3", "ESPTOOLPY_FLASHSIZE": "32MB", "ESPTOOLPY_FLASHMODE": "dio",
    "ESPTOOLPY_FLASHFREQ": "80m", "SPIRAM_MODE_OCT": True, "SPIRAM_SPEED_80M": True,
    "PARTITION_TABLE_CUSTOM_FILENAME": "partitions.csv", "FATFS_API_ENCODING_UTF_8": True,
    "ESP_MAIN_TASK_STACK_SIZE": 24576, "APP_REPRODUCIBLE_BUILD": True, "PM_ENABLE": True,
    "LWIP_TCP_WND_DEFAULT": 23040, "LWIP_TCP_RECVMBOX_SIZE": 18, "ESP_WIFI_RX_BA_WIN": 12,
    "ESP_DEFAULT_CPU_FREQ_MHZ": 240,
}
FORBIDDEN = (
    b"TEST-LINK", b"diagnostics ready", b"probe removed", b"/ram/Books", b"RAM diagnostic volume",
    b"bench start", b"replay start", b"/sd/XABC-test-", b"SD contact high", b"read-only resume",
    b"read-only opened", b"read-only totals", b"panel test %u turns", b"@R%d", b"@K%u",
    b"KAI-SETUP", b"PERF062", b"PERF080", b"ART090", b"@P%u", b"32 MB", b"33554432",
)


def checksums(files):
    return "".join(f"{sha256(data).hexdigest()}  {name}\n" for name, data in files.items()).encode()


def verify_preview():
    html = (OUT / "xabcink.html").read_text()
    blobs = re.findall(r"decode\('([A-Za-z0-9+/=]{60,})'\)", html)
    assert len(blobs) == 2
    assert b64decode(blobs[0], validate=True) == (OUT / "reader.wasm").read_bytes()
    assert b64decode(blobs[1], validate=True) == public_book(OUT / "sample.xb")


def verify_build(files):
    config = json.loads((FW / "config/sdkconfig.json").read_text())
    for name, value in CONFIG.items():
        assert config.get(name) == value, (name, config.get(name))
    cache = (FW / "CMakeCache.txt").read_text()
    assert re.search(r"^XABC_TEST:[^=]+=OFF$", cache, re.M), "Diagnostic build"
    for name in ("xabcink.bin", "bootloader/bootloader.bin"):
        data = files[name]
        assert data[0] == 0xE9 and data[12:14] == b"\x09\x00" and data[23] == 1, name
        assert sha256(data[:-32]).digest() == data[-32:], f"Image digest mismatch: {name}"
    assert sha256(files[PARTS[2]]).hexdigest() == LAYOUT, "Unexpected partition layout"
    assert files["ota_data_initial.bin"] == b"\xff" * 8192
    assert files["flash_args"].decode().splitlines() == [
        "--flash_mode dio --flash_freq 80m --flash_size 32MB",
        "0x0 bootloader/bootloader.bin", "0x10000 xabcink.bin",
        "0x8000 partition_table/partition-table.bin", "0xe000 ota_data_initial.bin",
    ]
    app = files["xabcink.bin"]
    free = 0x640000 - len(app)
    assert free >= 0, "Application exceeds an OTA slot"
    print(f"Application slot: {free} bytes free")
    assert app[80:112].split(b"\0")[0] == b"xabcink"
    assert app[144:176].split(b"\0")[0] == b"v5.4.3"
    version = app[48:80].split(b"\0")[0].decode("ascii")
    assert re.fullmatch(r"\d+\.\d+\.\d+", version)
    assert f'set(PROJECT_VER "{version}")' in Path("CMakeLists.txt").read_text()
    assert not any(sig in app for sig in FORBIDDEN), "Unexpected diagnostic or legacy marker"
    assert Path("main/send.html").read_bytes() + bytes(1) in app
    offset = app.find(public_book(OUT / "system.xb"))
    assert offset > 0 and offset % 2 == 0
    return version


def notices(version):
    build = json.loads((FW / "project_description.json").read_text())
    assert build["target"] == "esp32s3" and build["project_version"] == version
    files = third_party(OUT)
    for name in ("OFL-LXGW.txt", "OFL-Noto.txt", "Seeed-Sticky.txt"):
        files["licenses/" + name] = Path("licenses", name).read_bytes()
    files["licenses/ESP-IDF.txt"] = (Path(build["idf_path"]) / "LICENSE").read_bytes()
    files["LICENSE"] = Path("LICENSE").read_bytes()
    files["NOTICE"] = Path("NOTICE").read_bytes()
    qr = Path("main/qr/qrcodegen.h").read_bytes()
    stb = Path("main/stb_image.h").read_bytes()
    files["licenses/Nayuki.txt"] = qr.split(b"*/", 1)[0] + b"*/\n"
    files["licenses/stb.txt"] = stb.rsplit(b"This software is available under 2 licenses", 1)[1]
    assert b"Copyright" in files["licenses/Nayuki.txt"] and b"MIT License" in files["licenses/stb.txt"]
    return files


def package():
    verify_preview()
    files = {name: (FW / name).read_bytes() for name in PARTS}
    version = verify_build(files)
    (FW / "SHA256SUMS").write_bytes(checksums(files))
    files["Install.txt"] = Path("docs/install.txt").read_bytes()
    assert files["Install.txt"].startswith(f"XABCInk {version} ".encode())
    files["Install.en.md"] = Path("docs/install.en.md").read_bytes()
    files.update(notices(version))
    for data in files.values():
        scan(data)
    files["SHA256SUMS"] = checksums(files)
    dest = OUT / f"xabcink-{version}.zip"
    staging = dest.with_suffix(".zip.partial")
    try:
        with zipfile.ZipFile(staging, "w") as z:
            for name, data in files.items():
                info = zipfile.ZipInfo("XABCInk/" + name)
                z.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
        with zipfile.ZipFile(staging) as z:
            assert z.testzip() is None and len(z.namelist()) == len(files)
            for name, data in files.items():
                assert z.read("XABCInk/" + name) == data
        staging.replace(dest)
    finally:
        staging.unlink(missing_ok=True)
    result = checksums({dest.name: dest.read_bytes()})
    Path(str(dest) + ".sha256").write_bytes(result)
    print(dest, len(files), "files", dest.stat().st_size, result.decode().split()[0])


if __name__ == "__main__":
    package()
