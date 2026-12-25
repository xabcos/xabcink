# 版本记录 · Changelog

## 0.9.2 · 2026-12-24

- 阅读区向四周扩展。32 像素字号两侧各留 16 像素，每行可排 14 个汉字。Wider pages with 16 px side margins and 14 full-width characters per line at 32 px.
- 空书架保留原阅读记录。恢复时可回退至另一份有效存档，整包书籍与单本 EPUB 分开保存。Empty shelves preserve saved positions. A second valid record can recover a session. Packed books and loose EPUBs have separate save files.
- 休眠期间更换书卡，旧卡的内存进度不会套用到新卡。The wake-up record is tied to the card that created it.
- 小图标随正文排版，混排插图保持原始比例。整页插图两侧可翻页，中部可放大。Small icons flow with the text. Page edges turn even on full-page illustrations. Tap the center to zoom.
- 无线传书在下一次开启时识别和回收带有内部标记的未完成传输。The transfer screen recovers marked partial uploads when it next opens.
- 增加双语文档、固定依赖校验、发布包检查和可重复构建设置。Added bilingual guides, pinned build inputs, installer checks and reproducible build settings.

0.9.1 及更早版本的安装包不在此源码树中。Earlier installers are separate from this source tree.
