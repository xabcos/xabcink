# 发布检查 · Release checks

[简体中文](../README.md) · [English](../README.en.md) · [构建命令 · Commands](build.md)

## 0.9.2 · 2026-12-24

以下数字来自本次本地检查。样机、主机和浏览器结果分开记录。测试材料只包含原创短篇、合成数据及本机书卡的汇总计数。

These results are from local runs. Device readings, native tests and browser simulations have different coverage. Only aggregate counts from the physical card are recorded here.

| 环境 · Environment | 实际覆盖 · Observed coverage |
| --- | --- |
| ESP32-S3 · reTerminal Sticky | SSD1677、GT911、8 MiB PSRAM、32 MiB 闪存。真机诊断只读检查 8 本书、204 个章节、415 张插图，错误 0。Read-only traversal and image decoding on a physical unit. |
| 原生渲染与 WebAssembly | 三篇原创短篇、五档字号、110 帧逐像素一致。110 frames matched across five sizes and three built-in stories. |
| 显示与输入 · Panel and input | 384,000 个像素、1,000 组局部刷新区域、触摸边界和过期触摸拒绝。Pixel mapping, update windows and stale input rejection. |
| 阅读位置 · Resume | 128 本书的书签、尾部写入中断、旧格式迁移、空书架、换卡及重试。128 bookmarks, truncated tail, legacy migration, empty shelf, card replacement and retry. |
| 合成大书 · Large synthetic EPUB | 134,943,176 B，720 章正反遍历。单章在 64 px 下为 19,376 页。Streamed upload, navigation across all chapters, exact page boundaries and deletion on macOS. |
| 连续阅读 · Interaction sequence | 20,000 次操作，混合翻页、字号、页脚、书签、目录、休眠与恢复。20,000 actions across page turns, text size changes, footer toggles, bookmarks, contents, sleep and restore. |
| 无线传书逻辑 · Transfer logic | 20,000 次重连竞争、授权失效、传输中断、进程退出、临时文件归属、重名保护和删除确认。20,000 reconnect races plus interrupted uploads, partial-file recovery and deletion checks. |
| WebKit · macOS | 手机及桌面尺寸，模拟上传、取消、删除，以及本地预览续读和全屏切换。Mock HTTP on mobile and desktop layouts, local resume and fullscreen. |
| 内存检查 · Instrumentation | 原生 C++ 常规和大书测试通过 AddressSanitizer 与 UndefinedBehaviorSanitizer。Native standard and large-book tests passed under ASan and UBSan. |

实机先通过备用应用分区验证。写入主分区后校验全部 32 MiB 闪存，备用分区为空。连续两次启动都识别全部 8 本书，恢复到同一处。源码 ZIP 在仓库外解压重建，使用同一套工具链和已校验的依赖，得到相同的应用、引导程序、ELF、预览和安装包。

After a trial boot in the alternate slot, the release was installed in the primary slot. A full 32 MiB flash check verified the installation and empty alternate slot. Two boots restored the same position with all eight books present. Rebuilding the extracted source archive outside Git with the same toolchain and verified inputs reproduced the application, bootloader, ELF, preview and installer byte for byte.

## 字形复核 · Glyph comparison

对比 macOS 27.3 和 26.7.3 的 CoreText 输出，三篇正文、字形索引、字宽表和界面资源一致。解开六档点阵后，系统包的 68,340,480 个像素中有 3,749 个不同，试读包的 5,358,340 个像素中有 206 个不同。单个字形最多相差 4 个像素，没有新增空白字形。打包只接受两组已核对的完整摘要，不混用不同平台生成的资源。

CoreText on macOS 27.3 and 26.7.3 produced identical stories, indexes, widths and interface assets. Across six bitmap sizes, 3,749 of 68,340,480 system pixels and 206 of 5,358,340 sample pixels differed. No glyph became blank. The maximum change was four pixels per glyph. Packaging accepts only reviewed pairs of SHA-256 digests.

## 排版 · Page layout

正文使用 480 × 800 的有效显示区。下表列出五档字号的排版参数。每行字数按等宽汉字计算，首行缩进、标点避头尾、英文断词及插图会改变实际容量。

The active surface is 480 × 800. Counts assume full-width Chinese characters on a continuous line. Indentation, punctuation, word boundaries and illustrations change actual page capacity.

| 字号 · Size (px) | 单侧留白 · Side margin (px) | 每行汉字 · Cells per line |
| ---: | ---: | ---: |
| 24 | 12 | 19 |
| 32 | 16 | 14 |
| 36 | 6 | 13 |
| 48 | 16 | 9 |
| 64 | 16 | 7 |

全屏阅读时，普通续页从第 16 像素开始排版，底部保留至少 12 像素。打开菜单时，分隔线前留出 12 像素，不截断半行文字。整页插图可铺满屏幕。

Full-screen continuation pages start at y = 16 and leave at least 12 pixels below the text. Opening the menu keeps the last complete text line clear of its divider. Image-only pages can use the entire display.

## 发布包 · Distribution

```sh
python3 tools/check_source.py
python3 tools/package.py
python3 tests/packaging.py
```

先按[构建文档](build.md)在全新目录生成正式固件。打包程序核对分区、镜像摘要、内置内容、固件标识和发行文件清单。负向测试只改动内存中的副本，验证损坏文件和诊断配置会被拒绝。最终上传前，请从解压目录执行安装指南里的文件校验。

Start from a clean release build. The packager checks the layout, image digests, built-in material, firmware identity and archive contents. The negative tests modify in-memory copies only. Verify the extracted contents with the installation guide before publishing.

## 诊断与边界 · Hardware coverage

单独的测试检出可以在生成资源后运行 `XABC_TEST=ON tools/firmware.sh`。它只编译诊断固件。仅在已备份的适配开发板上使用。诊断指令仅在该模式下有效，串口参数为 115200 8N1。书架空闲、测试目录为空时，发送单个大写字母，无需换行。

In a separate test checkout, generate the assets and build the diagnostic image with the command above. Use a backed-up development unit. Wait for the ready message on the 115200 8N1 console with an idle, empty diagnostic shelf. Send one uppercase letter without a line ending.

| 指令 · Command | 行为 · Behavior |
| --- | --- |
| `B` | 只读打开卡上书籍并尝试翻页。Open the books on the card and exercise page turns without saving. |
| `V` | 在上述基础上遍历章节并解码插图。Also walk the spine and decode images. |
| `P` | 使用内置短篇检查真实面板翻页、待机恢复、书签及整屏刷新。Exercise the physical panel with bundled text, standby, bookmarks and a full refresh. |

成功解码不保证每张图的视觉效果。正式安装前请另用可擦写测试卡和真实手机检查以下项目。不要在唯一一份书库上进行删除或断电测试。

Successful decoding does not measure visual fidelity. Use a separate test card and a physical phone for these remaining checks. Keep the only copy of a library away from destructive tests.

- 手指触摸、实体按键和持续翻页后的残影。Physical touch, buttons and visible ghosting after prolonged reading.
- 手机入网、授权、上传、断线后重新授权、删除及拔卡恢复。Wi-Fi association, approval, transfer, reconnection, deletion and card recovery.
- 写入中断后的文件系统一致性、长时间休眠和电池续航。Filesystem consistency after power interruption, extended sleep and battery life.
