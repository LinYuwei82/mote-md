# Fenestra 与旧壳 PDF 导出对比（1.0.40）

## 结论

**修复后通过（2026-12-03）。** Fenestra 壳已不再走框架的整页 `export_pdf`，而是与旧壳共用 `shell/mac/pdf_export.mm`：导出前进入 `body.pdf-export`，按安全切点分页，逐页抓取后拼成 A4。用同一份 `welcome.md` 重新导出，**5 页 A4，逐页渲染与旧壳基线逐像素一致**，页边距、正文字体/字号、代码字体、表格与图片分页、无 UI 残留均对齐。复验数据与可重复命令见下文「修复后复验」。

### 修复前结论（历史记录）

修复前 Fenestra 版导出为 **1 页 1165 × 6366 pt** 连续页面，无 A4 页边距/分页，使用屏幕字体并包含状态栏，**不可接受**。修复前的差异与补齐项保留在下方，作为基线记录。

## 复现依据

### 环境与版本

| 项 | 值 |
| --- | --- |
| 系统 | macOS 15.8.3（24H241） |
| 旧壳 | `dist/Mote-macOS-native-1.0.40.dmg`，`com.mote.Mote` 1.0.40（build 37） |
| 旧壳 DMG SHA256 | `cfb0d95d52ef2181c4b81ee11425127383d67ceb7d4e8108536044264c62031a` |
| Fenestra | `dist/Mote-Fenestra-macOS-native-1.0.40.dmg`，`com.mote.MoteFenestra` 1.0.40（build 37） |
| Fenestra DMG SHA256 | `cc6a5b8de5500c4b3d9ae64e9b816c4b0d928db019fa437b3bc1aff5af2cc581` |
| 样本 | `resources/samples/welcome.md` + `resources/samples/sample-diagram.png` |
| 样本 SHA256 | `fe4012ad8aeffe2dcc0fe453635efd8d8d21a7456d5ee55bcdce776db83ba399` / `b5cbdc551f1fe729ce5af30731211ab4ae4858e418d166227ff369b985a59c98` |
| 分析工具 | `pdfinfo`（Poppler）、PyMuPDF 1.28.2 |
| 逐页分析辅助 | `pdfinfo`、`pdftoppm`、PyMuPDF `get_text("dict")` / `get_images` |

样本包含标题、段落、列表、任务列表、7 种语言的代码块、1 个 16 行表格和 1 张 PNG 图片，覆盖本次需要观察的版式元素。

### 导出方式

两份 PDF 都由发布用 DMG 内的应用直接导出，使用应用自带的自动化导出入口，不经过键盘/保存面板：

```bash
# 旧壳
open -n -a /Volumes/Mote/Mote.app \
  --env MOTE_COMMAND=exportpdf \
  --env MOTE_PDF_AS=/tmp/mote-pdf-cmp/old.pdf \
  /tmp/mote-pdf-cmp/doc/welcome.md

# Fenestra
open -n -a /Volumes/MoteFenestra/MoteFenestra.app \
  --env MOTE_COMMAND=exportpdf \
  --env MOTE_PDF_AS=/tmp/mote-pdf-cmp/fenestra.pdf \
  /tmp/mote-pdf-cmp/doc/welcome.md
```

两个导出入口均直接调用各自的 PDF 导出实现：

- 旧壳：`MoteCommand::ExportPdf` → `MoteExportPdf` → `shell/mac/pdf_export.mm`（`pdfBegin` / 安全切点 / A4 拼装）。
- Fenestra：`MoteFenestraShell exportPdf` → `_runtime->export_pdf(...)` → `fns::kernel::detail::CocoaWebView::export_pdf`，即 `createPDFWithConfiguration:nil` 单次整页导出。

### 产物

| 文件 | 页数 | 页面尺寸 | 大小 | PDF 版本 | SHA256 |
| --- | --- | --- | --- | --- | --- |
| [旧壳 PDF（基线）](pdf-parity/old-shell-1.0.40-welcome.pdf) | 5 | 595.28 × 841.89 pt（A4） | 165,568 B | 1.3 | `15d65815bc49bda03aa0bd8707bb61cc454526b2f1dcec2d7a6fa5771ac4fe4e` |
| [Fenestra 修复前 PDF](pdf-parity/fenestra-before-1.0.40-welcome.pdf) | 1 | 1165 × 6366 pt | 219,622 B | 1.4（Quartz） | `d7f08a26465b5100768dce33e7674177a07d2cb2294c3862359f161ca611518d` |
| [Fenestra 修复后 PDF](pdf-parity/fenestra-fixed-1.0.40-welcome.pdf) | 5 | 595.28 × 841.89 pt（A4） | 165,568 B | 1.3 | `c1d740e37ce7fdcb532c657f4070c18a07ee3586c08de68a2e9eaaee3551653c` |

## 修复前逐项对比

| 项目 | 旧壳 | Fenestra（修复前） | 判定 |
| --- | --- | --- | --- |
| 页数与纸张 | 5 页，A4 595.28 × 841.89 pt | 1 页，1165 × 6366 pt | 差异明显 |
| 页边距 | 源码配置左右 37.6 pt、上下 45.4 pt；实测正文左边界 37.60 pt、首行顶部约 46.04–54.46 pt | 内容列 x=229.4–933.7（宽 704.4 pt），无纸张页边距概念 | 差异明显 |
| 正文字体 | Open Sans Regular + PingFang SC Regular，10.33 pt | SFNS Regular + PingFang UI Display SC，16.5 / 15.68 pt | 差异明显 |
| 代码字体 | Courier 9.30 pt | JetBrains Mono Light 14.02 / 13.32 pt | 差异明显 |
| 分页 | 按块/行盒/图片安全切点排页 | 无分页，单页连续 | 缺失 |
| 表格 | 整表位于第 4 页（约 y=101.6–617），未跨页 | 单页内 y≈4460–5230；若按 A4 100% 打印，分页线 5051.3 pt 落在表格内部 | 差异明显 |
| 图片 | 第 5 页完整放置（37.6, 46.1）–（229.6, 238.1） | 单页内 y=5377.5–5633.5，本身完整；但打印分页不可控 | 单页完整，整体不合格 |
| 应用 UI | 无状态栏、无目录/工具栏 | 底部含状态栏文字，y=6348.4–6361.3 | 缺陷 |
| 正文宽度 | 520.08 pt（A4 减左右页边距） | 704.4 pt | 差异明显 |

补充说明：

- 旧壳字体与尺寸来自 `resources/web/src/css/80-pdf.css` 的 `body.pdf-export` 与 `shell/mac/pdf_export_model.inc`；实测 PDF 字体名与字号和该配置一致。
- Fenestra 没有调用前端的 `pdfBegin()` / `pdfContentReady()`，因此 `body.pdf-export` 打印样式未生效，导出的是屏幕态页面，状态栏也一起进入 PDF。
- 旧壳第 5 页图片完整；第 4 页表格完整；代码块均未在页边界被劈开。这验证了旧壳「安全切点 + 不劈开表格/代码块/图片」的分页策略。
- Fenestra 只有一页，所以表格和图片在文件内部没有被切断；问题在于没有 A4 分页，交给阅读器/打印机时才产生不可控的切断。

## 必须补齐的具体项

以下项目按优先级排列，全部完成并重新用同一份样本验收后，才可恢复「与 Typora 等价 / A4 多页」的表述。

1. **导出态与外壳清理**
   - Fenestra 在 `Runtime::export_pdf` 前调用前端 `window.mote.pdfBegin()`，并等待 `pdfContentReady()`；导出完成后调用 `pdfEnd()`。
   - 恢复 `body.pdf-export` 规则：隐藏 `#statusbar`、`#toc`、`#find-bar`、代码工具按钮、块手柄等外壳元素。
   - 参考：`resources/web/src/80b2-mermaid-init.js`、`resources/web/src/css/70-print.css`。

2. **A4 纸张与页边距**
   - 页面统一 `MediaBox` 595.28 × 841.89 pt。
   - 左右 37.6 pt、上下 45.4 pt，正文宽 520.08 pt。
   - 参考：`shell/mac/pdf_export_model.inc` 的 `kPdfPageW` / `kPdfPageH` / `kPdfMargin*`。

3. **打印排版样式**
   - 导出时启用 `body.pdf-export`：Open Sans + PingFang SC + Courier，正文 10.33 pt、行高 1.53，正文宽 693.44 px（520.08 pt）。
   - 参考：`resources/web/src/css/80-pdf.css`。

4. **安全切点与分页**
   - 移植 `pdfSafeCuts` 思路，按块边界、行盒边界、图片边界返回切点。
   - 表格、代码块、图片、标题后不断页；页内无切点的超高块整段缩放，宁可缩小也不劈开。
   - 参考：`resources/web/src/80a-export-html.js`、`shell/mac/pdf_export_model.inc` 的 `pdfPlanPages()`。

5. **A4 多页组装**
   - 每页单独 `createPDF` 后按 A4 `MediaBox` 组装，内容按页边距缩放/平移到正文区。
   - 不能继续使用框架当前的 `createPDFWithConfiguration:nil` 单页导出。
   - 参考：`shell/mac/pdf_export_assemble.inc`。

6. **字体与图片等待**
   - 导出前等待内嵌字体与图片解码完成，避免图片高度为 0 或被画成空白。
   - 拼装时同族字体只嵌入一次，保留文本层可搜索。

7. **边界保护**
   - 保留旧壳的页数上限（200 页）与「文档过长/超高元素」失败提示，不能静默丢页。

8. **验收基线**
   - 同一份 `welcome.md` 导出应为 5 页 A4。
   - 表格完整位于第 4 页，图片完整位于第 5 页，代码块不跨页。
   - PDF 中无状态栏文字；正文使用 Open Sans / PingFang SC 10.33 pt，代码使用 Courier 9.30 pt。
   - 与旧壳 PDF 逐页比对页边距、分页位置、字体与元素完整性。

## 修复后复验（2026-12-03）

### 实现方式

- Fenestra target 直接编译旧壳的 `shell/mac/pdf_export.mm`；`requestPdfExport` 调用 `MoteExportPdf(_webViewBridge, path, ...)`，不再调用框架的整页 `export_pdf`。
- 导出链路与旧壳一致：`pdfContentReady()` 等待图片/字体/图表 → `pdfBegin()` 进入 `body.pdf-export` 并取安全切点 → 分段 `createPDF` → `pdfAssemble()` 拼成 A4。
- 检查后确认 Fenestra 壳已经通过 `_webViewBridge` 持有 `WKWebView`，因此**不需要修改 Fenestra 框架**；此前评估的 `export_pdf_rect` 方案未采用，框架工作树保持干净。

### 与基线的逐项对照

| 项目 | 旧壳 1.0.40 基线 | Fenestra 修复后 | 结果 |
| --- | --- | --- | --- |
| 页数/纸张 | 5 页，595.28 × 841.89 pt | 5 页，595.28 × 841.89 pt | 一致 |
| 第 1 页边距（左/上） | 37.60 / 54.46 pt | 37.60 / 54.46 pt | 一致 |
| 正文 | Open Sans + PingFang SC，10.33 pt | 同左 | 一致 |
| 代码 | Courier，9.30 pt | 同左 | 一致 |
| 表格 | 整表在第 4 页 | 整表在第 4 页 | 一致 |
| 图片 | 整图在第 5 页 | 整图在第 5 页 | 一致 |
| UI 残留 | 无状态栏 | 无状态栏 | 一致 |
| 110 dpi 逐页渲染 | — | 5/5 页逐像素一致 | 通过 |
| 逐页文本层 | — | 5/5 页文本一致 | 通过 |

文件大小同为 165,568 B；SHA256 与旧壳不同（`c1d740e3…` vs `15d65815…`），差异来自 PDF 交叉引用偏移/对象顺序，渲染与文本层完全一致。

### 边界保护实测

| 用例 | 结果 |
| --- | --- |
| 空文档 | 与旧壳一致，导出 1 页 A4（编辑器占位内容）；真正无正文时走「导出失败：没有可导出的正文」 |
| 120 行长表格 | 5 页 A4，120 行全部保留且逐像素与旧壳一致，单元格不被劈开 |
| 200 × 4000 超大图片 | 3 页 A4，图片整体缩放到第 2 页，不跨页、不裁切，逐像素与旧壳一致 |
| 超过 200 页 / 超过 13800 px 单块 | 保留旧壳检查：「文档过长，无法完整导出」/「文档中有超高元素，无法完整导出」 |

### 可重复验收

```bash
# 基线：docs/pdf-parity/old-shell-1.0.40-welcome.pdf
# 候选：重新导出的 Fenestra PDF
python3 tools/dev/pdf_layout_check.py \
  docs/pdf-parity/old-shell-1.0.40-welcome.pdf \
  docs/pdf-parity/fenestra-fixed-1.0.40-welcome.pdf
```

脚本检查页数、每页纸张尺寸、左右上下页边距、字体/字号、110 dpi 逐页渲染；输出 `RESULT: PASS` 才通过。依赖 PyMuPDF：`python3 -m pip install pymupdf`。

边界用例可按下面方式复现（与报告中的结果一致）：

```bash
# 120 行长表格
printf '| 序号 | 名称 | 说明 |\n| --- | --- | --- |\n' > /tmp/table.md
for i in $(seq 1 120); do
  printf '| %s | 行 %s | 这是第 %s 行。 |\n' "$i" "$i" "$i" >> /tmp/table.md
done

# 200 x 4000 超大图片
sips -z 4000 200 resources/samples/sample-diagram.png --out /tmp/tall.png
printf '# 超大图片\n\n![tall](/tmp/tall.png)\n' > /tmp/huge.md
```

用 `MOTE_COMMAND=exportpdf MOTE_PDF_AS=<输出.pdf> MoteFenestra.app --args <文档.md>` 分别导出后，再跑上面的脚本对比。

### 仍然不达标的项

- 无。当前 `welcome.md` 基线、长表格、超大图片、空文档四类用例均与旧壳逐像素一致。
- 说明：Fenestra Windows 的 PDF 导出仍走 Chromium，不在本次 macOS 范围内；本次只对 macOS Fenestra 壳负责。

## 文档中的现状描述

README、决策记录与技术方案中的 Fenestra PDF 描述已更新为「修复后通过」，并链接到本报告；不再保留「尚未验证」「A4 多页」或「当前不接受」的模糊表述。
