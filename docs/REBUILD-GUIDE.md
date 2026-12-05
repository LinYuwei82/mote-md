# Mote 复刻技术方案（交给 AI 的重建手册）

> 历史归档：命令与路径可能已过时，勿照做。
>
> **当前做法（先看这里）**：外壳已是纯原生。旧壳为 macOS AppKit + WKWebView、Windows Win32 + WebView2（macOS 线上 1.0.40；Windows 回退通道）；仓库另有一套 Fenestra 外壳（macOS `shell/fenestra_mac/` 已进入当前发布链，Windows `shell/fenestra_win/` 自 2026-12-04 joint-flip 起为默认发布链，首版 1.0.41+38）。目录为 `core/`、`modules/update/`、`modules/update-fenestra/`、
> `modules/win_encoding/`、`shell/mac/`、`shell/win/`、`shell/fenestra_mac/`、`shell/fenestra_win/`、
> `resources/web/`、`native/`、`tools/`、`packaging/`、`docs/`。
> 旧壳构建：`cmake -S native --preset macos-release` → `build/release`；`cmake -S native --preset windows-release` → `build/windows`；
> 构建命令 `cmake --build build/release|build/windows`。
> Fenestra 构建：`cmake -S native -B build/fenestra -G Ninja -DMOTE_FENESTRA_SHELL=ON -DMOTE_FENESTRA_ROOT=/path/to/fenestra`
> → `cmake --build build/fenestra --target MoteFenestra`。
> 旧壳打包 `tools/package/package_macos.sh`（`--dmg` 额外出 DMG）、`tools/package/package_windows.ps1`、
> `packaging/build_installer.ps1`；当前 macOS 发布链用 `tools/package/package_fenestra_macos.sh`（签名/公证/DMG+zip）。
> 发布：tag `<project>-v<semver>+<build>`（版本读 `VERSION.txt`、构建号读 `BUILD.txt`）。
> 下文写于 Qt 外壳时代，`Mote.pro` / `src/` / qmake / `macdeployqt` 等仅作历史参考；
> 当前架构以 [技术方案](技术方案.md)、[WEBVIEW-ARCHITECTURE](WEBVIEW-ARCHITECTURE.md)
> 与 `native/CMakeLists.txt` 为准。

> 目的：让另一个 AI 在不重复试错的前提下，按本文件重建 Mote 这个项目。
> 结论先行：**外壳是原生实现（macOS：AppKit + WKWebView；Windows：Win32 + WebView2），正文交给系统 WebView；前端是零依赖的原生 JS，靠一套「块模型 + 零位移标记」维持所见即所得；PDF 与复制等平台能力全部回到原生侧实现，不依赖网页 API。**
>
> 本文件只写有代码或文档依据的结论。标注「未验证」的条目不要当成设计承诺。

**目录**：0 产品定义 · 1 验收线 · 2 选型与硬约束 · 3 文件地图 · 4 块模型 · 5 消息协议 · 6 平台宿主 · 7 PDF · 8 构建打包 · 9 调试验证 · [10 坑清单（P01–P43）](REBUILD-PITFALLS.md) · 11 重建路线 · 12 禁止事项 · 13 已知限制 · 14 最小骨架 · [15 打包坑点详解](REBUILD-PACKAGING-PITFALLS.md)

---

## 0. 一句话产品定义

一个 Markdown 查看 / 编辑器：窗口、菜单、文件读写、打包由原生外壳（macOS：AppKit；Windows：Win32）负责，正文的渲染与编辑交给系统 WebView（macOS：WKWebView，Windows：WebView2），不引入任何前端框架、bundler 或运行时。

核心交互：**正文按空行切块，点击某块就在原位显示该块 Markdown 原文，其余块保持渲染效果；离开即重新渲染。** 这不是整篇切换源码，而是逐块就地编辑。

---

## 1. 成品验收线（重建完成的判据）

按优先级从高到低，前一条不过就不要做后一条：

1. 打开 `.md`，中文、表格、代码块、图片、任务列表渲染正确。
2. 点击任意块 → 原位变成可编辑的 Markdown 原文；点别处 → 变回渲染态，且**块宽高不跳**（零位移）。
3. `Cmd/Ctrl+S` 保存，字节与原文一致；未保存关闭时弹「保存 / 不保存 / 取消」。
4. `Cmd/Ctrl+Z` / `Shift+Cmd/Ctrl+Z` 能撤销/重做到任意一步编辑，包括改代码块语言。
5. 代码块：语法高亮、行号、语言徽标、复制按钮、语言选择器（搜索 + 键盘 + 自定义语言）。
6. 「文件 → 导出 PDF」得到 A4 多页、无页眉页脚、文字可选中、图片与中文正常的 PDF；表格铺满正文宽，代码块在不超过一页时整块保留、不跨页劈开。
7. 打包产物能在干净机器上双击运行（macOS 需右键打开；Windows 需 Data 目录可写）。

---

## 2. 选型与理由（不要重新论证，直接照抄）

| 决策 | 选择 | 理由 | 被否方案 |
| --- | --- | --- | --- |
| 外壳 | 原生：macOS AppKit + WKWebView、Windows Win32 + WebView2 | 不引入第三方运行时，包体最小（.app 约 4 MB、exe 约 0.6 MB） | Electron（体积 100MB+）、Tauri（Rust 依赖链）、Qt 外壳（包体 40MB 量级，已于 2026-11-19 删除） |
| 正文渲染 | 系统 WebView | 排版、选区、输入法、滚动交给系统内核；HTML/CSS 表达 Markdown 语义最快 | QtWebEngine（+100MB Chromium）、QTextDocument 自绘（旧实现，见 `backup/`，已删除） |
| 前端 | 原生 JS + CSS，无框架、无构建 | 页面只有一个，状态都在 DOM 上；引入框架会带来构建链和版本噪音 | React/Vue + Vite |
| Markdown 解析 | 自写轻量解析（`editor.js`） | 只需要「块级切分 + 行内标记」，第三方库会把标记吃进 DOM，破坏零位移 | marked / markdown-it |
| 语法高亮 | 自写词法扫描（`highlightCode`） | 同上，且要按行号栏与编辑态定制 | highlight.js / Prism |
| 撤销 | 整篇快照 + 绝对偏移 | 语义简单、与输入法/跨块选区不冲突 | 细粒度 diff（在块模型上极易错） |
| PDF | 原生侧抓取 + 自绘分页 | WebKit/WebView2 的现成 PDF 接口都不能直接给 A4 分页 | 网页里 `window.print()`（不可控、会被外壳布局污染） |
| 版本号 | 仓库根 `VERSION.txt` 单一来源 | CMake 构建期注入 `Info.plist` 与 Windows 资源，避免多处手改 | 手写 plist / rc |

**硬约束（改动会连带破坏其它功能，重建时必须当成不变量）：**

1. **零位移**：进入/离开编辑态不改变任何块的宽度与高度；行内标记必须零宽。
2. **`dataset.raw === textContent`**：代码块、表格、分隔线是显式例外（围栏 / `|` / 对齐行不进文本）。
3. **标记不进入选区复制**：复制出去是标准 Markdown，不能带 UI 控件文字。
4. **块几何只在该变的地方变**：插入/转换只影响目标块及其下方块。
5. **撤销以整篇快照为单位**：任何改 `raw` 的新交互都必须走同一条历史入口。

---

## 3. 文件地图（重建时按这个骨架建仓）

```
VERSION.txt               版本号唯一来源（单行 x.y.z）
native/CMakeLists.txt     唯一的构建入口：按平台生成 target，拷贝前端/字体/示例
core/
  json / base64 / paths   协议解析、图片解码、路径与 file:// 目录
  js_bridge               外壳 → 页面的脚本片段
  editor_controller       页面代次、ready 缓存、消息分发、脏标记
  image_store             assets/ 落盘与重名处理
  command_table           菜单唯一来源
  inject_chunks           大文档分片切分（UTF-8 安全）
  update                  更新清单解析、版本比较与升级判定
  recent_files            最近打开列表：去重、上限 10、最新在前（存储由两端壳各自落地：UserDefaults / HKCU）
shell/mac/               AppKit + WKWebView：多窗口（AppDelegate 注册表）、菜单、对话框（含 about_window 关于面板）、PDF/HTML、拖放、更新检查
shell/win/               Win32 + WebView2：多窗口（main.cpp 循环 + 注册表 + GWLP_USERDATA 路由）、菜单、对话框（含 about_dialog 关于模态框）、拖放、PDF/HTML、更新检查
resources/
  web/editor.html         唯一页面骨架（三个占位符：CSS / mermaid / JS）
  web/editor.css          全部样式（含打印与 PDF 清理）
  web/editor.js           解析 + 渲染 + 编辑 + 历史 + 菜单
  fonts/                  JetBrains Mono（Light/Regular/Bold）+ OFL
  icons/ samples/         图标、内置示例
  win/                    Windows 图标资源（app.ico）
tools/package/             package_macos.sh / package_windows.ps1
packaging/                 build_installer.ps1 / mote.iss / macos 资源
tools/preflight.sh        干净目录构建 + 启动冒烟（macOS）
docs/                     架构、决策、验收、发行说明
```

**页面组装方式**：`editor.html` 只有 `__MOTE_CSS__`、`__MOTE_MERMAID__`、`__MOTE_JS__` 三个占位符。外壳读取产物内的 `web/editor.html`、`web/editor.css`、`web/mermaid.min.js`、`web/editor.js`（macOS 在 `Contents/Resources/web/`，Windows 在 exe 同级 `web/`），内联后写到**文档同目录**的隐藏文件 `.mote-preview-<pid>.html`，再加载该文件。这一段是坑 P01 的解，不要改成 `loadHTMLString`。

**`editor.js` 体积警告**：单文件 5.8k 行已经偏大。重建时可以拆成「解析 / 渲染 / 编辑 / 历史 / 浮层」五个 IIFE 文件，但**不要引入 AMD/ESM/bundler**——原生按顺序拼进 `__MOTE_JS__` 即可，保持零构建。

---

## 4. 前端块模型（最容易被写错的部分）

### 4.1 数据源

- 整篇 Markdown 存在内存字符串里；渲染后每个块 `div.block` 上挂 `dataset.raw`（该块原文）。
- 块按**空行**切分；代码块、表格、列表会吸收内部空行，切分时要有状态机，不能简单 `split(/\n\s*\n/)`。
- 块间空行数量属于内容：切块时同时量出文首、块间与文末的换行数（每块之前的值挂在
  `data-gap`），序列化按实际数量拼回，不能固定拼 `\n\n`；选区与撤销的绝对偏移也要
  按实际间隔累加，不能假设「每块 +2」。
- 渲染时行内标记（`**`、`` ` ``、`[]()`）不删除，包进 `display:inline-block; width:0` 的 `.mk` 里；这样 `textContent` 与原文逐字对齐，光标偏移 = 原文偏移。
- 代码块是例外：围栏不进 DOM，语言存在 `dataset.lang`，拼回原文时再补首行围栏。

### 4.2 三种模式

| 模式 | DOM | 说明 |
| --- | --- | --- |
| 渲染态 | `.block` 内是渲染结果 | 默认 |
| 编辑态（单块） | 该块 `contenteditable`，显示 `dataset.raw` | 其余块不动 |
| 源码态 | 隐藏 `#editor`，显示 `textarea#source` | `Cmd+E`；切换不切断历史 |

### 4.3 历史

- `commitHistory()` 前把整篇序列化成快照（`stateText`），带绝对偏移；`undo/redo` 重建 DOM 后按偏移恢复光标。
- 201 步以内的普通文档不优化；超大文档每次输入序列化整篇，是已知代价。
- **任何绕过 `commitHistory` 的 `raw` 修改都会让撤销失效**——这是最常见的回归。

### 4.4 查找高亮

用绝对定位的矩形覆盖层，不往正文插 `<mark>`（插了就会改 `textContent` 与偏移）。替换只在「整段命中且不跨标记边界」时执行，否则明确拒绝并说明原因。

---

## 5. 消息协议（原生 ⇄ 页面）

页面 → 原生（`window.webkit.messageHandlers.mote.postMessage` / `window.chrome.webview.postMessage`）：

| type | 载荷 | 含义 |
| --- | --- | --- |
| `ready` | — | 页面初始化完成，可以注入文档 |
| `dirty` | `value` | 内容是否与上次载入/保存不同 |
| `save` | `text` | 请求保存整篇 |
| `open` | — | 请求打开对话框 |
| `image` | `source,name,mime,data` | 图片字节，原生写 `assets/` 后回调 |
| `status` / `error` | `message` | 状态栏 / 错误 |
| `view` | `toc,source,zoom` | 视图状态，Qt 同步菜单勾选 |
| `openLink` | `href` | `Cmd+Click` 链接 |
| `export` | `html` | 导出 HTML |
| `clipboardWrite` | `text,html?` | 页面算好的内容写入系统剪贴板 |
| `clipboard` | `command` | 请求原生执行 copy/cut/paste |
| `log` | `message` | 诊断日志（仅 `MOTE_KEYLOG=1`） |

原生 → 页面（`evaluateJavaScript` / `ExecuteScript`）：

`window.mote.setMarkdown` / `focus` / `undo` / `redo` / `toggleToc` / `toggleSource` / `zoomBy` / `resetZoom` / `insertImage` / `newDocument` / `state` / `exportHtml` / `pdfBegin` / `pdfEnd` / `format` / `clipboardCopy`。

**页面代次**：每次 `loadPage` 递增 `m_pageGeneration`，写进页面 URL 的 fragment；`ready` 带回代次，旧代次的迟到消息直接丢弃。没有这道防线，快速切换文档会注入错内容。

---

## 6. 平台宿主实现要点

### 6.1 macOS（`shell/mac/web_host_view.mm`）

1. 用 `WKWebView` + `loadFileURL:allowingReadAccessToURL:` 加载隐藏临时页面（P01）。
2. `WKScriptMessageHandler` 收 `NSDictionary` → `NSJSONSerialization` → JSON 字符串 → `core/json` 解析。
3. **按键**：`NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown` 接管 `Cmd+Z / Shift+Cmd+Z / Cmd+Y`，返回 `nil` 吞掉事件；其它按键放行（P04、P05）。
4. **拖放**：`WKWebView` 子类注册 `NSPasteboardTypeFileURL`，`draggingEntered` 只接受 md/图片，`performDragOperation` 把真实路径交给 `handleNativeFileDrop`。
5. **PDF**：见第 7 节。
6. 诊断：`MOTE_KEYLOG`、`MOTE_EVAL`、`MOTE_SNAPSHOT`、`MOTE_PDF_AS`、`MOTE_EXPORT_AS`。

### 6.2 Windows（`shell/win/web_host_view.cpp`）

1. `WebView2Loader.dll` 必须与 exe 同级；CMake 的 POST_BUILD 步骤负责复制，不能写死构建子目录（P33）。
2. 文档创建前用 `AddScriptToExecuteOnDocumentCreated` 注入消息桥，`editor.js` 一加载就会 `post ready`，桥必须先生效。
3. 快捷键走 `ICoreWebView2AcceleratorKeyPressed`，在 `AcceleratorKeyPressed` 里把 `Ctrl+Z` 等转成 `window.mote.undo()` 并标记 handled。
4. `PrintToPdf` 在 `ICoreWebView2_7`，打印设置工厂在 `ICoreWebView2Environment6`；Runtime < 108 直接报错，不做降级（P29）。
5. 拖放用 OLE `IDropTarget`，与 macOS 共用 `moteIsMarkdownPath/moteIsImagePath` 判定。
6. 中文路径：全程 UTF-8 `std::string` ↔ `std::wstring`（Win32 边界才转），不要经过本地代码页。

---

## 7. PDF 导出（两端实现完全不同，别想统一）

### 7.1 macOS：抓取 + 自绘分页

现成接口都不满足：

- `createPDFWithConfiguration:` 只能出**一张长页**，且单页高度上限 14400pt（200in），超出部分被裁；
- `printOperationWithPrintInfo:` 在本项目页面上会失控：20 秒内写 408–982MB 不返回（WebKit 的问题，不是参数写错）。

采用的方案（`shell/mac/pdf_export.mm`）：

1. 页面加 `body.pdf-export`，清掉工具头栏、语言徽标、箭头、复制按钮、TOC、查找条。
2. 页面侧返回全部**安全切点**（块边界、行盒边界、图片边界），原生 `pdfPlanPages()` 先按 A4 内容区（595.28×841.89pt，左右 37.6pt，上下 45.4pt）排页；页内没有切点的超高原子块整段缩放进一页，宁可缩小不劈开。
3. `pdfChunks()` 每页单独 `createPDFWithConfiguration`，保证每页内容流只含本页内容（文本层干净）。
4. 再按整篇抓一遍超高页（`pdfFontChunks()`，中间产物不落盘、不受 14400pt 限制），只用来收集“超集字体”。
5. `pdfAssemble()` 手工拼 PDF：复制每页对象并重写引用，把各页字体程序（`FontFile*`）换成同族超集对象，每族只嵌入一次；页对象统一 A4 `MediaBox`，内容用 `cm` 变换贴到内容区顶部。
6. 上限 200 页；失败时删掉半成品文件并发 `pdfExportFailed`。

关键顺序：**先排页、后分包**。反过来会在包尾留下塞不下一页的空白页。字体按族共享后，59 页文档约 1.4MB（逐页各嵌子集时 4.2MB）。

关键顺序：**先排页、后分包**。反过来会在包尾留下塞不下一页的空白页。

### 7.2 Windows：PrintToPdf

- A4 `8.27×11.69in`，左右 `0.71in`，上下 `0.79in`，打印背景，关闭页眉页脚。
- 先 `window.mote.pdfBegin()` 隐藏外壳，脚本回调成功后再 `PrintToPdfAsync`，完成回调里 `pdfEnd()` 恢复。
- 失败路径必须把 `m_pdfPath` 清空并释放 COM 引用，否则再次导出会拿到脏状态。

### 7.3 共同前提

未保存文档导出前先落盘：PDF 里图片的相对路径按 `.md` 所在目录解析，没有路径就没有图片。源码模式下禁用导出（菜单灰显 + 快捷键不触发）。

---

## 8. 构建与打包

### 8.1 macOS

依赖：macOS 14+、Xcode CLT、CMake 3.25+（不需要 Qt）。

```bash
cmake -S native --preset macos-release && cmake --build build/release
bash tools/package/package_macos.sh --dmg --clean-dist
```

脚本固定七步：构建（`build/release`，每次清空重建）→ 依赖自检（不得链接 Qt）→ 去 rpath/strip → 签名/公证 → 做 DMG → 组装 zip → 外部路径自检。
自检要求 `otool -L/-D` 中 `/opt/homebrew`、`/usr/local`、`/Users/` 均为 0 行。

产物：`dist/Mote-macOS-native-<ver>.dmg`（约 1.7MB）、`dist/Mote-macOS-native.zip`（`.app` 约 4.1MB，含 Sparkle.framework）。

### 8.2 Windows

`tools/package/package_windows.ps1` 出绿色版 `dist/Mote-Windows.zip`（exe + `WebView2Loader.dll` + `web/` + `fonts/`）；
`packaging/build_installer.ps1` 用 Inno Setup 6 出安装版 `dist/Mote-Setup-<版本>.exe`。
WebView2 SDK（NuGet 1.0.2903.40）放在仓库外，用 `WEBVIEW2_SDK` 覆盖路径。

### 8.3 版本号

- 唯一来源：仓库根 `VERSION.txt`（单行 `x.y.z`）。
- CMake 读取后同时注入编译宏、macOS `Info.plist` 与 Windows `app.rc` 的版本字段。
- 不要在任何脚本里再写一份版本常量；打包脚本自动用版本号命名产物。

---

## 9. 调试与自动化验证

| 手段 | 用法 | 用途 |
| --- | --- | --- |
| `MOTE_EVAL` | 页面就绪约 1.2s 后执行一次 JS，结果打到 stderr（`JSLOG EVAL ...`） | 只读核对 DOM/状态，替代肉眼 |
| `MOTE_KEYLOG=1` | 打印 JS 日志、原生按键链、Qt 快捷键、最终菜单表 | 查「菜单有、按了没反应」 |
| `MOTE_SNAPSHOT` | 截图到指定 png | 视觉回归 |
| `MOTE_PDF_AS` / `MOTE_EXPORT_AS` | 跳过保存对话框 | 自动化导出 |
| `tools/preflight.sh` | 仓库状态 → 独立目录构建 → 启动冒烟 | 提交前自检 |
| `pbcopy` + `Cmd+V` | 往页面输入 ASCII | 避免 AppleScript `keystroke` 触发中文输入法候选窗 |

自动化经验：

- 用真实坐标点击前，先注入探针记录 `mousedown/mouseup/click` 的 target 与坐标，确认点中的是目标元素（曾经点到 `gutter` 而不是徽标）。
- 检查导出 HTML 是否残留 UI 时，只看 `<article>` 里的真实元素；直接全文搜 `code-tools` 会命中 CSS 选择器字符串，误判。
- `markModified()` 只调 `setWindowModified`，不会每次打印标题；dirty 验证看关闭按钮圆点或 `dirty` 消息，别等日志。

---

## 10. 坑清单（按症状查）

完整 P01–P43 清单见 [REBUILD-PITFALLS.md](REBUILD-PITFALLS.md)。

---
## 11. 重建路线（给 AI 的分阶段任务）

每个阶段都以「可运行 + 可验收」结束，不要跳步。

### M0 骨架可跑（半天量级）
- 建 qmake 工程、`webwindow`、`webview.h` 抽象、`webviewbase`。
- 页面能加载 `editor.html` 内联版，显示一段固定 Markdown。
- 验收：启动即见渲染结果，`MOTE_EVAL` 能读到 `document.body.innerText`。

### M1 只读渲染
- 块切分、行内标记、表格、代码块高亮、行号、图片、任务列表、TOC。
- 验收：`dataset.raw === textContent` 对普通块成立；代码/表格/分隔线按例外处理。

### M2 块级编辑
- 单击进编辑态、失焦回渲染态、零位移、光标偏移映射。
- 保存/打开/脏标记/未保存确认。
- 验收：编辑前后块 `top/height` 不变；保存字节与原文一致。

### M3 历史与查找
- 整篇快照撤销、重做、查找覆盖层、替换边界拒绝。
- 验收：20 步连续编辑可完整回退；跨标记替换被拒绝并有提示。

### M4 代码块增强
- 复制按钮、语言徽标、语言选择器、展开箭头、打印清理。
- 验收：复制内容与 `<code>` 逐字节一致；下拉不被裁剪；PDF/打印无 UI。

### M5 PDF 与导出
- macOS 抓取 + 分页 + 拼接；Windows PrintToPdf。
- 验收：800 段长文档导出为多页 A4，无截断、无空白页、中文与图片正常。

### M6 打包与发布
- `package_macos.sh --dmg`、Windows 脚本、preflight、版本号、发行说明、tag、发行页。
- 验收：干净目录构建通过；DMG 挂载启动冒烟通过；依赖自检 0 行。

---

## 12. 明确不要做的事

1. 不要用 `loadHTMLString` 加载正文页。
2. 不要引入 Markdown/高亮库，也不要把语法标记从 DOM 删掉。
3. 不要在页面上用 `navigator.clipboard` 写系统剪贴板。
4. 不要试图用 `printOperationWithPrintInfo:` 做 PDF。
5. 不要把行号放进代码滚动容器，也不要用 `position: sticky` 固定它。
6. 不要在 `app.rc`/`Info.plist` 里另立版本号来源。
7. 不要在 `.code-tools` 上加回底部分隔线（0.3.3 已按设计去掉）。
8. 不要为了「更快」把整篇快照撤销换成细粒度 diff——历史与输入法会打架。
9. 不要用 `scrollIntoView` 给浮层列表定位。
10. 不要把助手说明、临时路径写进发行说明与发行页正文。

---

## 13. 已知限制（照实写进 README，不要承诺）

- macOS 仅 arm64；Ad-hoc 签名、未公证。
- 查找/替换在 Qt 时代不跨块；当前原生版已支持跨块命中与替换（跨标记/结构边界仍主动拒绝），以 README 为准。
- 上下方向键在 Qt 时代不跨块；当前原生版已支持块间移动，以 README 为准。
- 源码模式无语法高亮，目录隐藏。
- 深色模式只覆盖正文区，菜单栏/工具栏跟随系统。
- 锚点链接按 GitHub 风格 slug 在文档内跳转（中文保留、去标点、空格转 `-`，重名加 `-1`）；图片不包 `<a>`，`Cmd+Click` 不跳转。
- 撤销是整篇快照，超大文档有性能上限。
- 输入法候选窗、长按连发、触控板手势只能人工确认。

---

## 14. 最小骨架（示意，不是可直接编译的完整实现）

> 下面 14.1 的 `:/web/...` / qrc 读法是 Qt 时代示意。当前实现从 bundle 资源读取：
> macOS 为 `Contents/Resources/web/`，Windows 为 exe 同级 `web/`，代码见
> `shell/mac/web_host_view_page.inc` 与 `shell/win/web_host_view_page.inc`；不要按 qrc 路径实现。

### 14.1 页面组装与加载

```cpp
// 读 qrc → 内联 → 写到文档目录隐藏文件 → 用文件 URL 加载
QString html = readAll(QStringLiteral(":/web/editor.html"));
html.replace(QStringLiteral("__MOTE_CSS__"), readAll(QStringLiteral(":/web/editor.css")));
html.replace(QStringLiteral("__MOTE_MERMAID__"), readAll(QStringLiteral(":/web/mermaid.min.js")));
html.replace(QStringLiteral("__MOTE_JS__"),  readAll(QStringLiteral(":/web/editor.js")));

const QString page = baseDir.toLocalFile()
    + QStringLiteral("/.mote-preview-%1.html").arg(QCoreApplication::applicationPid());
writeFile(page, html);

// macOS
[web loadFileURL:[NSURL fileURLWithPath:page.toNSString()]
  allowingReadAccessToURL:[NSURL fileURLWithPath:baseDir.toLocalFile().toNSString()]];
```

注入 `<base href="file:///文档目录/">` 后再 `setMarkdown`，相对图片才能解析。

### 14.2 消息分发（两端共用）

```cpp
void WebViewBase::handleMessage(const QString &json)
{
    const QJsonObject m = QJsonDocument::fromJson(json.toUtf8()).object();
    const QString type = m.value(QStringLiteral("type")).toString();

    if (type == QLatin1String("ready"))  { m_pageReady = true; flushPending(); }
    else if (type == QLatin1String("dirty")) { emit dirtyChanged(m.value("value").toBool()); }
    else if (type == QLatin1String("save"))  { emit saveRequested(m.value("text").toString()); }
    else if (type == QLatin1String("open"))  { emit openRequested(); }
    else if (type == QLatin1String("image")) { saveImageBytes(...); }
    else if (type == QLatin1String("clipboardWrite")) { writeClipboard(m); }
    else if (type == QLatin1String("export")) { finishExportHtml(m.value("html").toString()); }
}
```

要点：`ready` 之前收到的文档/导出请求先缓存，`ready` 后统一 flush；`ready` 必须带页面代次。

### 14.3 块渲染循环（JS）

```js
function mountBlocks(blocks) {
  root.textContent = '';
  blocks.forEach(function (raw) {
    var el = document.createElement('div');
    el.className = 'block';
    el.dataset.raw = raw;          // 唯一真相
    renderBlock(el, raw);          // 渲染态 DOM
    root.appendChild(el);
  });
  normalizeCodeScrolls(root);      // P15
}
```

编辑态进入时用 `dataset.raw` 重建该块文本；离开时重新 `renderBlock`，前后不得改动其它块。

---

## 15. 打包坑点详解

macOS / Windows 的打包细节与交付前自检见 [REBUILD-PACKAGING-PITFALLS.md](REBUILD-PACKAGING-PITFALLS.md)。
