# 构建与测试 · Build and test

[简体中文](../README.md) · [English](../README.en.md)

## 本机预览 · Native preview

在项目根目录运行。使用 Apple Silicon Mac、Xcode 命令行工具、Python 3.9+ 和原生 Rust 工具链。跨内核对照还需要 Node.js。字形由 CoreText 生成，交互测试使用 WebKit。首次构建需要网络。下载项固定在 [fetch.py](../tools/fetch.py) 和 [inputs.sha256](../tools/inputs.sha256)，校验通过后才写入缓存。

Run in the repository root on an Apple Silicon Mac with Xcode Command Line Tools, Python 3.9+ and a native Rust toolchain. Node.js is needed for the cross-renderer comparison. CoreText generates glyphs and WebKit runs the interaction tests. The first build downloads pinned inputs and verifies their hashes before caching them.

```sh
tools/build.sh --host
open out/xabcink.html
tools/parity.sh
tools/check-large.sh
```

| 命令 · Command | 覆盖范围 · Coverage |
| --- | --- |
| `tools/build.sh --host` | 字体、预览、排版、图文导入、缓存、进度、触摸、扫码、传书与删除。Build assets, run the native core and exercise the preview and transfer page in WebKit. |
| `tools/parity.sh` | 以原创短篇生成三册 EPUB，逐帧对比设备端排版和 WebAssembly。Compare SD rendering with the offline preview across all five sizes. |
| `tools/check-large.sh` | 合成超过 128 MiB 的 EPUB，测试传输、翻页、跳章和删除。Exercise a large file and 720 chapters in a temporary folder. |
| `XABC_SANITIZE=ON tools/check.sh` | 针对原生 C++ 测试启用 AddressSanitizer 和 UndefinedBehaviorSanitizer。Instrument the native C++ test programs. |

上述测试不会连接 USB 或操作真实书卡。无线传书的网页测试使用模拟请求。设备射频、供电、残影和真实写卡仍需人工检查。

These tests never access a USB device or a real card. The browser tests use simulated HTTP requests. Check radio behavior, power, panel ghosting and writes to a real card separately.

部分版本的 Apple Clang 没有 WebAssembly 后端。可安装 Homebrew 的 `llvm` 或通过 `WASM_CXX` 指定支持 wasm32 的编译器。不同 macOS 版本的 CoreText 可能产生少量像素差异。本地预览核对短文、章节和数据完整性，正式安装包还会核对完整字形文件的 SHA-256。

Some Apple Clang versions lack a WebAssembly backend. Install Homebrew LLVM or point `WASM_CXX` at a compiler with wasm32 support. CoreText rendering can vary across macOS versions. Local previews check text, chapters and data integrity. Distribution builds also require the approved SHA-256 of each complete font pack.

## 官网 · Website

完整 Git 检出中的 `pages/` 可直接部署，官网使用单独的试读书库。开发时编辑 `src/reader.js` 和 `src/device.css`。在本机预览构建完成后，可用 Node.js 22.12+ 生成静态资源并验证官网。以下命令只更新本地文件。固件源码归档排除了官网和专用工具。

A full Git checkout includes a static site in `pages/` with a separate library. Edit `src/reader.js` and `src/device.css`, then use Node.js 22.12+ after the native preview build to regenerate and test the local site. These commands do not deploy anything. Firmware source archives omit the site and its dedicated tools.

```sh
node tools/pages.mjs
python3 tests/pages.py
node tests/collection.mjs
```

## 固件 · Firmware

按 [ESP-IDF v5.4.3 官方指南](https://docs.espressif.com/projects/esp-idf/en/v5.4.3/esp32s3/get-started/linux-macos-setup.html) 安装依赖。示例将 SDK 放在仓库外。已有相同版本的工具链时，直接激活后构建。

Follow the linked ESP-IDF setup guide for prerequisites. This example keeps the SDK outside the checkout. If the same release is installed, activate it and skip the clone and install steps.

```sh
git clone --recursive --branch v5.4.3 https://github.com/espressif/esp-idf.git "$HOME/esp/esp-idf-v5.4.3"
"$HOME/esp/esp-idf-v5.4.3/install.sh" esp32s3
. "$HOME/esp/esp-idf-v5.4.3/export.sh"

tools/build.sh
python3 tools/package.py
```

正式构建默认关闭诊断选项。构建和打包均不自动刷机。设备端组件由 ESP-IDF 的 Xtensa 工具链交叉编译。打包时检查应用版本、分区、诊断标记、字体、内置短文及第三方声明。只分发校验过的 ZIP，切勿打包整个 `out/`。

Diagnostics are off by default. Neither command flashes a device. ESP-IDF cross-compiles for Xtensa. Packaging checks the version, partition layout, diagnostic markers, fonts, stories and notices. Distribute the verified ZIP only. The build directory may contain personal material.

| 输出 · Output | 用途 · Purpose |
| --- | --- |
| `out/xabcink.html` | 三篇原创试读，离线打开。Self-contained preview with three original stories. |
| `out/firmware/xabcink.bin` | 单独的应用镜像。Application only. |
| `out/firmware/flash_args` | 本次构建产生的分区和偏移。Bootloader, table, OTA metadata and app offsets. |
| `out/xabcink-<version>.zip` | 安装文件、说明、校验值和声明。Installer, guides, checksums and notices. |

## 本地书籍 · Personal books

可选传入三本 EPUB 生成私有文字预览，输出为 `out/我的书架.html` 和 `out/private.xb`。只在本机使用。完整图文请在设备上直接阅读原始 EPUB。不要提交书籍、日志、SD 内容或刷机备份。

Optionally pass three EPUB paths after `--host` to build a private text preview. The two files above contain your books. Keep them local. Use the original EPUBs on the reader for illustrations. Never commit books, logs, SD contents or flash backups.

## 可重复构建 · Reproducible builds

从两个不同绝对路径下的干净检出开始。使用相同版本的 macOS、编译器、ESP-IDF 与字体。分别执行完整构建和打包，然后在一处运行以下命令，将 `OTHER` 替换为另一处的项目路径。

Build and package clean checkouts in two distinct absolute paths with the same macOS, compiler, ESP-IDF and font versions. Set `OTHER` to the second checkout before comparing outputs.

```sh
cmp out/firmware/xabcink.bin "$OTHER/out/firmware/xabcink.bin"
cmp out/firmware/xabcink.elf "$OTHER/out/firmware/xabcink.elf"
cmp out/xabcink-0.9.2.zip "$OTHER/out/xabcink-0.9.2.zip"
(cd out && shasum -a 256 -c xabcink-0.9.2.zip.sha256)
```

只使用新的工作目录进行发布，避免继承 `out/sdkconfig` 或诊断配置。字形哈希不符合预期时，请先核对字体、操作系统及渲染差异，再决定是否更新基准。

Package from a fresh checkout to avoid stale configuration or diagnostics. When a font hash differs, investigate the inputs, OS and rendered pages before changing the reference.

[CI 工作流](../.github/workflows/check.yml)在主分支推送和拉取请求时运行原生与浏览器检查。手动触发还可构建固件并验证安装包。工作流不接触设备，也不自动发布。

手动运行时可选 `compare_fonts`，将新生成的两份原创短文点阵包存放一天用于比对。默认关闭。仅比较字形时可关闭 `firmware`。

The optional manual input `compare_fonts` retains the two generated story packs for one day to compare glyphs. It is off by default. Turn off `firmware` to run just the host checks and comparison.

CI runs native and browser checks on pull requests and pushes to main. A manual run can also build and validate the ESP32-S3 installer. It has no device or publishing step.
