# 参与开发 · Contributing

[简体中文](README.md) · [English](README.en.md) · [构建与测试 · Build and test](docs/build.md)

## 复现问题 · Reproduce a problem

请注明固件版本、板型、操作顺序、预期结果和实际结果。排版问题请附字号、进度栏状态及一段可公开的最小示例。可以用 [测试用例](tests/import_test.py) 的方式生成 EPUB。报错日志请只保留相关行，删除书名、路径、设备地址、序列号和网络信息。

Include the firmware version, board, steps, expected result and actual result. For layout issues, specify the font size and footer setting. Reproduce the problem with a small synthetic EPUB. Trim logs and redact book titles, paths, network details and device identifiers.

## 提交更改 · Submit a change

1. 每次集中解决一个问题。先用合成数据复现，再加回归测试。Keep each change focused. Reproduce the issue with a synthetic fixture and add a regression test.
2. 修改排版时，核对五档字号和本机与浏览器的逐帧结果。修改存储时，覆盖旧存档、空书架、换卡和写入中断。For layout changes compare all five sizes across renderers. For storage changes cover old records, an empty shelf, card swaps and interrupted writes.
3. 在 Apple Silicon Mac 上运行以下检查。涉及硬件时另做[真机检查](docs/verification.md)，在提交说明里区分本机测试和硬件实测。Run the checks below on an Apple Silicon Mac. For hardware changes document separately what you tested on the board.

```sh
python3 tools/check_source.py
tools/build.sh --host
tools/parity.sh
tools/check-large.sh
git diff --check
```

请保留第三方组件的原始许可和来源。修改构建依赖时同步更新校验值与声明。请勿提交设备备份、真实书籍、下载的字体、原始串口日志或构建产物。

Preserve upstream licenses and attribution. Review checksums and notices whenever a dependency changes. Keep backups, personal books, downloaded fonts, raw logs and build artifacts out of Git.
