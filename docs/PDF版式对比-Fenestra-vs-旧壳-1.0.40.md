# Fenestra 与旧壳 PDF 导出对比（1.0.40）

## 结论

**不可接受。** 用同一份代表性文档实测，Fenestra 版导出的 PDF 与旧壳（按 Typora A4 样张分页）存在结构性差异：

- 旧壳输出 **5 页 A4（595.28 × 841.89 pt）**，按安全切点分页；Fenestra 输出 **1 页 1165 × 6366 pt** 的连续页面。
- 旧壳使用导出态打印样式（Open Sans + PingFang SC + Courier，正文 10.33 pt，正文宽 520.08 pt）；Fenestra 使用屏幕样式（SFNS + PingFang UI Display + JetBrains Mono，正文 16.5 / 15.68 pt，内容列宽 704.4 pt）。
- Fenestra 导出结果底部包含应用状态栏「正在导出 PDF…中文 972 字 · 英文 349 词」，旧壳不会包含。
- Fenestra 页面宽 1165 pt，大于 A4 纸宽 595.28 pt；按 A4 直接打印会裁切，或缩放约 51% 后才放得下，分页位置也不可控。

因此当前不能宣称 Fenestra 的 PDF 与 Typora 等价，也不能沿用「A4 多页」的用户承诺。必须补齐下文列出的项目后重新验收。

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
| [旧壳 PDF](pdf-parity/old-shell-1.0.40-welcome.pdf) | 5 | 595.28 × 841.89 pt（A4） | 165,568 B | 1.3 | `15d65815bc49bda03aa0bd8707bb61cc454526b2f1dcec2d7a6fa5771ac4fe4e` |
| [Fenestra PDF](pdf-parity/fenestra-1.0.40-welcome.pdf) | 1 | 1165 × 6366 pt | 219,622 B | 1.4（Quartz） | `d7f08a26465b5100768dce33e7674177a07d2cb2294c3862359f161ca611518d` |

## 逐项对比

| 项目 | 旧壳 | Fenestra | 判定 |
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

## 文档中的现状描述

在补齐上述项目前，README、决策记录与技术方案中的 Fenestra PDF 描述已改为「已实测比对、当前不接受」，并链接到本报告；不再保留「尚未验证」或「A4 多页」的模糊表述。
