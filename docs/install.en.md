# Install XABCInk on a reTerminal Sticky

[中文安装说明](https://xabcink.com/#guide) · [Seeed device guide](https://www.seeedstudio.com/sticky/docs/zh/device-guide/ai-assisted-development/) · [esptool v4](https://docs.espressif.com/projects/esptool/en/release-v4/esp32s3/esptool/basic-commands.html)

The release targets a Seeed reTerminal Sticky with an ESP32-S3, 32 MB flash and 8 MB PSRAM. Installation replaces the bootloader, partition table, OTA selection and primary application. Use a reliable USB data cable and power supply. Keep the board connected until verification completes.

1. Back up your entire microSD card, including any hidden files. Turn off the reader and remove the card. Extract the release and change into the XABCInk folder.
2. Create a Python 3.9+ virtual environment, verify the extracted files and install esptool. On Windows use `py -3 -m venv .venv` and `.venv\Scripts\activate.bat` in Command Prompt.
3. List serial ports before and after connecting the powered device. Replace `PORT` in the following commands with the new port. Close other serial applications.

```sh
python3 -m venv .venv
source .venv/bin/activate
python -c "from pathlib import Path;import hashlib,sys;rows=[x.split('  ',1) for x in Path('SHA256SUMS').read_text().splitlines()];bad=[p for h,p in rows if hashlib.sha256(Path(p).read_bytes()).hexdigest()!=h];print(bad or 'OK');sys.exit(bool(bad))"
python -m pip install "esptool>=4.8,<5"
python -m serial.tools.list_ports
python -m esptool --chip esp32s3 --port PORT flash_id
python -m esptool --chip esp32s3 --port PORT get_security_info
```

Stop if the checks fail, flash size differs, secure boot or flash encryption is active, or download mode is restricted. Leave the device security settings unchanged.

## Back up before writing

Use a new filename for each backup. Keep it private. The flash image may contain account or network data. Verify it against this device before continuing.

```sh
python -m esptool --chip esp32s3 --port PORT --after no_reset read_flash 0x0 0x2000000 backup.bin
python -c "from pathlib import Path;import sys;sys.exit(0 if Path('backup.bin').stat().st_size==33554432 else 'Invalid backup')"
python -m esptool --chip esp32s3 --port PORT --after no_reset verify_flash 0x0 backup.bin
```

## Install

Use the complete set of files from the same release. Stop on any error. Avoid `erase_flash` and `--force`.

```sh
python -m esptool --chip esp32s3 --port PORT write_flash --flash_mode dio --flash_freq 80m --flash_size 32MB 0x0 bootloader/bootloader.bin 0x8000 partition_table/partition-table.bin 0xe000 ota_data_initial.bin 0x10000 xabcink.bin
```

Wait for verification and restart. Confirm that the built-in stories open. Put the reader to sleep, insert the card and wake it. Copy DRM-free UTF-8 EPUBs to `Books/` at the card root. Tap the sides to turn pages and the bottom edge to show or hide progress.

## Restore

Back up the current device and card first. Use only a verified full backup made on this same unit. Restoration replaces the entire flash contents.

```sh
python -m esptool --chip esp32s3 --port PORT write_flash 0x0 backup.bin
python -m esptool --chip esp32s3 --port PORT verify_flash 0x0 backup.bin
```
