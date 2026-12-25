# XABCInk

**简体中文** · [English](README.en.md)　　[在线试读](https://xabcink.com/) · [安装指南](docs/install.txt) · [从源码构建](docs/build.md) · [版本记录](CHANGELOG.md)

面向 ESP32-S3 墨水屏设备的离线 EPUB 阅读系统。把书放进 microSD 卡，打开就能读。轻点底边，收起进度，把整页留给书。下次唤醒时，回到上次读到的地方。

<p align="center">
  <img src="docs/images/shelf.png" width="30%" alt="书架，包含三篇原创短文">
  <img src="docs/images/full.png" width="30%" alt="楷体全屏阅读">
  <img src="docs/images/menu.png" width="30%" alt="阅读菜单，五档字号、书架、目录和书签">
</p>

以上画面由阅读内核按 480 × 800 像素直接绘制。可先在浏览器试读，设备上的刷新速度和残影以实机为准。

<details>
<summary>展开查看进度栏与目录</summary>
<p align="center">
  <img src="docs/images/read.png" width="35%" alt="显示阅读进度">
  <img src="docs/images/toc.png" width="35%" alt="从目录返回书签">
</p>
</details>

## 在设备上阅读

已适配 **Seeed reTerminal Sticky**，使用 ESP32-S3、32 MB 闪存和 8 MB PSRAM。实测面板为 SSD1677，触摸控制器为 GT911。其他机型需要单独核对显示驱动、引脚、电源和分区布局。请先备份原固件和书卡，再按[安装指南](docs/install.txt)操作。

- **拷贝书籍**　将未加密、可重排的 UTF-8 EPUB 放进卡根目录的 `Books/` 文件夹。USB 用于供电和刷写，传书可用读卡器或 Wi-Fi。
- **无线传书**　在书架点「传书」，扫码连接临时热点，在阅读器上核对设备并点「允许」。再扫码或打开 [192.168.4.1](http://192.168.4.1/)，传完点「完成」。热点免密码且使用明文 HTTP，请在可信环境操作。断开连接需重新确认。
- **本地续读**　阅读位置和每本书的书签保存在书卡上。迁移时请保留 `Books/`、`XABCINK/` 以及已有的旧版 `XABCBOOK/`。不插卡也能阅读内置的三篇原创短文。

| 操作 | 手势或按键 |
| --- | --- |
| 翻页 | 点左右两侧，左右滑动，或用上下键 |
| 阅读菜单 | 点正文中央，或按确认键。五档字号为 24、32、36、48、64 像素 |
| 显示或隐藏进度 | 轻点底边，再点一次恢复 |
| 书签 | 点右上角添加或移除，在目录顶部跳回书签 |
| 放大插图 | 在屏幕中央点图放大，再点一次返回。整页是插图时可按确认键打开菜单 |
| 清除残影 | 长按上键约一秒，执行一次全屏刷新 |
| 休眠与唤醒 | 长按确认键休眠，短按唤醒 |
| 删除书籍 | 在书架长按书名，核对文件后再次确认。删除会永久移除卡上的 EPUB |

默认 32 像素字号下，左右各留 16 像素，每行可排 14 个汉字。[查看全部字号的排版参数](docs/verification.md)。

正文按章读取，字号变化后按文字位置重新排版。图片转换为黑白网点，支持常见 JPEG、PNG、BMP、静态 GIF 首帧及部分 SVG 内嵌位图。纯矢量图、固定版式、复杂 CSS 和超出内存的图片可能无法完整呈现。解码失败的插图保留提示，字库未覆盖的字符显示为方框。

## 在 Mac 上运行

使用 Apple Silicon Mac、Xcode 命令行工具、Python 3.9+ 和原生 Rust 工具链。首次构建会下载并校验字体。以下命令不会访问 USB 设备。

```sh
tools/build.sh --host
open out/xabcink.html
```

完整固件使用 ESP-IDF v5.4.3。见[构建与测试](docs/build.md)、[发布检查](docs/verification.md)和[贡献指南](CONTRIBUTING.md)。

| 目录 | 内容 |
| --- | --- |
| [src](src/) | 排版、EPUB、插图、刷新策略、进度和离线预览 |
| [main](main/) | Sticky 硬件、触摸、休眠、无线传书 |
| [tests](tests/) | 原生测试、合成 EPUB、浏览器和真机诊断 |
| [tools](tools/) | 固定版本依赖、字形生成、构建和打包 |

## 许可与第三方组件

XABCInk 原创代码与三篇内置短文采用 [Apache-2.0](LICENSE) 许可。第三方组件和字体采用各自的许可，详见 [NOTICE](NOTICE) 和 [licenses](licenses/)。

完整 Git 仓库还包含官网的 `pages/` 目录。额外试读书籍的权利归各自权利人所有，Apache-2.0 许可不涵盖这些内容。固件、离线预览和源码归档只包含三篇原创短文。
