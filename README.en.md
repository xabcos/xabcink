# XABCInk

[简体中文](README.md) · **English**　　[Try it online](https://xabcink.com/) · [Installation](docs/install.en.md) · [Build from source](docs/build.md) · [Changelog](CHANGELOG.md)

An offline EPUB reader for ESP32-S3 e-paper devices. Copy a book to a microSD card and open it. Tap the bottom edge to give the entire screen to the text. Wake the reader to pick up where you left off.

<p align="center">
  <img src="docs/images/shelf.png" width="30%" alt="Bookshelf with three original stories">
  <img src="docs/images/full.png" width="30%" alt="Full-screen reading in a Kai typeface">
  <img src="docs/images/menu.png" width="30%" alt="Reading menu with five sizes, shelf, contents and bookmark">
</p>

The reading engine rendered these 480 × 800 screens directly. The browser preview lets you try the controls. Refresh time and ghosting depend on the panel.

<details>
<summary>See the footer and table of contents</summary>
<p align="center">
  <img src="docs/images/read.png" width="35%" alt="Reading progress visible">
  <img src="docs/images/toc.png" width="35%" alt="Return to a bookmark from the contents">
</p>
</details>

## Read on the device

The supported target is the **Seeed reTerminal Sticky** with an ESP32-S3, 32 MB flash and 8 MB PSRAM. The tested unit has an SSD1677 panel controller and GT911 touch input. Check the display driver, pins, power circuitry and flash layout before porting to other boards. Back up the original firmware and card before following the [installation guide](docs/install.en.md).

- **Copy books** to `Books/` at the root of the card. Use DRM-free, reflowable UTF-8 EPUBs. Use a card reader or Wi-Fi to transfer books. USB provides power and firmware access.
- **Transfer over Wi-Fi.** Select 传书 on the shelf, scan the first code to join the temporary network and confirm the device with 允许 on the reader. Scan the next code or open [192.168.4.1](http://192.168.4.1/). Select 完成 to stop. Use a trusted environment because the hotspot is open and HTTP is unencrypted. Each new connection needs approval.
- **Keep your place.** Reading positions and one bookmark per book stay on the card. Preserve `Books/`, `XABCINK/` and any legacy `XABCBOOK/` directory when migrating. Three original stories are available without a card.

The device menus are in Chinese. The engine supports Chinese and English text.

| Action | Gesture or button |
| --- | --- |
| Turn a page | Tap either side, swipe horizontally or use the up and down keys |
| Reading menu | Tap the center or press Confirm. Choose 24, 32, 36, 48 or 64 px |
| Show or hide progress | Tap the bottom edge |
| Bookmark | Tap the upper right to toggle. Jump back from the top of the contents list |
| Enlarge an illustration | Tap an image in the center strip, then tap again to return. Press Confirm to open the menu on an image-only page |
| Clear ghosting | Hold Up for about one second to force a full refresh |
| Sleep or wake | Hold Confirm to sleep. Press briefly to wake |
| Delete a book | Hold its title on the shelf, check the filename and confirm. This permanently removes the EPUB from the card |

At the default 32 px size, the reader leaves 16 px on each side for a 14-character line of full-width Chinese text. [See all five page layouts](docs/verification.md).

The reader loads chapters on demand and preserves the text position when resizing. It renders common JPEG, PNG and BMP images, the first frame of GIF files and some bitmaps embedded in SVG. Pure vector art, fixed layouts, complex CSS and images that exceed available memory have limitations. Unsupported illustrations show a placeholder. Missing glyphs appear as squares.

## Try it on a Mac

Use an Apple Silicon Mac with Xcode Command Line Tools, Python 3.9+ and a native Rust toolchain. The first build fetches and verifies fonts. These commands do not access USB devices.

```sh
tools/build.sh --host
open out/xabcink.html
```

Firmware builds use ESP-IDF v5.4.3. See [building and testing](docs/build.md), [release checks](docs/verification.md) and [contributing](CONTRIBUTING.md).

| Directory | Contents |
| --- | --- |
| [src](src/) | Layout, EPUB, illustrations, refresh scheduling, progress and offline preview |
| [main](main/) | Sticky hardware, touch, sleep and Wi-Fi transfer |
| [tests](tests/) | Native tests, synthetic books, browser checks and device diagnostics |
| [tools](tools/) | Pinned dependencies, glyphs, builds and packaging |

## Licensing

The original XABCInk code and three bundled stories are licensed under [Apache-2.0](LICENSE). Third-party components and fonts retain their own licenses. See [NOTICE](NOTICE) and [licenses](licenses/).

A full Git checkout also contains the website under `pages/`. Its additional reading material belongs to its respective rights holders and falls outside the Apache-2.0 license. The firmware, offline preview and source archive include only the three original stories.
