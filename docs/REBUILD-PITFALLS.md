# Mote 重建手册 · 坑清单

## 10. 坑清单（按症状查）

### A. 页面加载与资源

**P01 `loadHTMLString:baseURL:` 下图片永远不显示**
WebKit 把页面当成无来源文档，拒绝一切 `file://` 子资源，`naturalWidth` 恒为 0。
→ 把内联后的页面写到文档同目录的隐藏文件，用 `loadFileURL:allowingReadAccessToURL:` 加载，并注入 `<base href>` 指回文档目录。只给 `baseURL` 不够。

**P02 临时文件残留**
异常退出会留下 `.mote-preview-<pid>.html`。
→ 加入 `.gitignore`；正常退出与换文档时删除；pid 命名避免多实例互踩。

**P03 qrc 改了但运行没变化**
前端资源编在二进制里，必须重跑 `rcc`。
→ 用 `make` 触发 `qrc_resources.cpp` 重编；改 `dist/` 里的 app 无效，必须重新打包。

### B. 按键与菜单

**P04 `Cmd+Z` 有菜单但页面收不到**
AppKit 的 NSMenu 在页面 `keydown` 之前消费 key equivalent；撤销/重做走 responder chain 的 `undo:`，是 WebKit 自己那套历史。
→ 用 `NSEvent` local monitor 在菜单匹配前分流，返回 `nil` 吞掉。

**P05 重做变成再撤销一次**
NSMenu 匹配字母快捷键时忽略 Shift，`Cmd+Shift+Z` 命中排在前面的「撤销」。
→ 同上，必须在 monitor 里先判断 Shift。

**P06 格式类快捷键（`Cmd+B` 等）无反应**
不注册 QAction 就会被系统吞掉，页面收不到。
→ 每个要在 WebView 内生效的组合键都注册原生 QAction，再调 `window.mote.format(...)`；新增键必须查重（`MOTE_KEYLOG=1` 打印全表）。

**P07 右键「转为」只作用到一块**
WebKit 在派发 `contextmenu` 前就把多块选区折成光标。
→ 在右键 `mousedown` 阶段保存 Range，`contextmenu` 时若点击落在保存范围内再恢复。

### C. 编辑模型

**P08 编辑态切换后块宽高跳动**
行内标记占位、边框/内边距变化、滚动条出现都会引起。
→ 标记一律零宽；编辑态与渲染态共用同一盒模型；代码块滚动条用 `normalizeCodeScrolls()` 归一化。

**P09 中文输入法组字时 Enter 被菜单/快捷键抢走**
组合态下 `keydown` 的 `isComposing` 不可靠。
→ 维护独立的 `composing` / `langComposing` 标志（`compositionstart` 置位、`compositionend` 清位），组字期间放行一切 Enter/Escape。

**P10 撤销后光标位置错乱**
重建 DOM 后没有恢复绝对偏移。
→ 快照里带光标绝对偏移，`rebuildFromSnapshot` 后按块定位恢复；找不到就退回块首。

**P11 表格里 Enter 多出一行，导致原文多一行**
块模型假设「一行 = 一条 raw」。
→ Enter 不新增行；新增行用末格 `Tab` 或 `Cmd+Enter`。

**P12 表格的 `|` 与对齐行把列宽撑乱**
→ 两者都做成零宽标记；对齐行放在隐藏 `<tr>`。

### D. 代码块

**P13 代码块渲染后少一行**
结尾的 `\n` 属于正文（末行后的空行），剥掉就会在编辑-重排往返中丢失。
→ 只吃掉围栏前那个 `\n`，结尾保留。

**P14 横向滚动时行号跟着跑**
行号在滚动容器内。
→ 行号独立成栏（`contenteditable=false` + `user-select:none`），放在 `.code-scroll` 之外；代码块只横向滚动，整块随页面纵向滚动，行号与代码行高保持一致。

**P15 重建后代码块高度少 15px**
WebKit 不把横向滚动条高度算进 `.code-scroll` 的 border box；只改 `overflow-x` 不会触发重算。
→ `overflow-y: auto` → 强制回流 → 还原（`normalizeCodeScrolls`）。

**P16 语言徽标能编辑，导致光标进不去/复制出错**
早期把徽标做成 `contenteditable`。
→ 徽标只做 `role=button`，不可编辑；改语言走 `applyCodeLang` → `dataset.lang` → `drawCode`，再 `scheduleDirty/commit`。

**P17 下拉被代码块 `overflow` 裁掉**
菜单嵌在 `.code-scroll` 或 `.block` 里。
→ 下拉挂 `document.body`，`position: fixed`，`z-index: 50`，按锚点矩形定位并钳进视口；滚动/缩放/重建 DOM 时关闭。

**P18 输入 `py` 时同时出现 Python 和「自定义 py」**
→ 候选先按 name/alias/关键词过滤；自定义项只在「输入为 ASCII 且没有任何前缀匹配」时追加；非 ASCII（如 `脚本`）只用于搜索。

**P19 候选列表滚动导致下拉关闭**
全局 `scroll` 监听把列表自身滚动也算作页面滚动；`scrollIntoView` 还会滚整页。
→ 捕获阶段监听时若 `menu.contains(event.target)` 直接返回；用 `scrollTop` 定位，不用 `scrollIntoView`。

**P20 打印/导出 PDF 里出现徽标、箭头、按钮、下拉**
→ `@media print` 与 `body.pdf-export` 两条路径都隐藏 `.code-tools`、`#lang-menu`、TOC、查找条；导出前若菜单开着先 `closeLangMenu()`。

**P21 展开箭头被复制进剪贴板**
用字符画箭头会进入 `textContent`。
→ 用纯 CSS 边框画空 `span`（无文本），`aria-hidden="true"`，旋转由 `aria-expanded` 控制。

### E. 剪贴板

**P22 复制按钮把行号/语言也带出去**
按钮在 `<pre>` 内，直接取 `textContent` 会带上 UI。
→ 只取 `<code>` 的正文；按钮 `contenteditable=false` 且不在 `<code>` 内；复制统一走 `clipboardWrite` 回原生写系统剪贴板，不另造逻辑。

**P23 网页侧 `navigator.clipboard` 不可用或行为不一致**
WKWebView / WebView2 的权限与安全上下文口径不同。
→ 所有写入都回传原生（Qt `QClipboard` / `NSPasteboard`），页面只负责算出 `text` 与可选 `html`。

**P24 复制任务列表带出复选框图形**
→ `copy` 处理器剔除 UI 标记，只输出 Markdown；复选框是 `aria-hidden` 的非文本节点。

### F. PDF

**P25 `createPDF` 抓整篇只得到前半段**
单页高度上限 14400pt，超出被裁。
→ 逐页抓取（每页 < 14400pt）；字体另抓一份超高页取超集，拼装时按族共享。

**P26 分页拼接处重复或缺行、文字被横向劈开**
切点没落在安全位置。
→ 页面侧返回块/行盒/图片的安全切点；先按 A4 排页，再把连续页分包；页内无切点的超高块整段缩放。

**P27 `printOperationWithPrintInfo:` 写盘失控**
本机实测 20s 内 408–982MB 不返回，属 WebKit 实现问题。
→ 不要重试、不要调参，直接放弃这条路。

**P28 PDF 里图片丢失**
文档未保存，没有目录可解析相对路径。
→ 导出前强制先保存；源码模式禁用导出。

**P29 Windows 上 PrintToPdf 失败**
Runtime < 108 或接口拿不到。
→ 明确报错「需要 108 或更高版本」，不做静默降级。

### G. 打包

**P30 `macdeployqt` 报 `Cannot resolve rpath QtPdf/QtSvg/虚拟键盘`**
这些框架本来就要删，是噪声。
→ 不要因此中断脚本；紧跟的「删除插件」步骤会清掉它们；最终以依赖自检的 0 行为准。

**P31 包体 30MB 下不去**
`libicudata` 约 32MB。
→ 与架构无关；要减只能换无 ICU 的 Qt 构建（未做）。

**P32 双击提示「已损坏」/ 无法打开**
Ad-hoc 签名、未公证，带 quarantine。
→ 文档写明右键「打开」；不做假公证。

**P33 Windows 绿色版报缺 `WebView2Loader.dll`**
复制目标目录写死 `release/`，MSVC 与 MinGW 产物目录不同。
→ 用 `$(DESTDIR)`；同时保留 `WEBVIEW2_SDK` 环境变量覆盖。

**P34 版本号三处不一致**
`app.rc` 是 rc.exe 直接编译，qmake 不替换。
→ `Mote.pro` 为准；`Info.plist` 用占位符自动展开；Windows 的 `FILEVERSION/PRODUCTVERSION/字符串` 手工同步，提交信息里写明。

**P35 安装包注册 `.md` 关联后图标与右键菜单不刷新**
Explorer 缓存了旧的关联信息。
→ 用 `SHChangeNotify`（`SHCNE_ASSOCCHANGED` + `SHCNF_IDLIST`）显式通知，安装与卸载两处都要调（`packaging/mote.iss` 已有实现）；不要去改系统图标缓存。

### H. 协作与发布

**P36 iCloud 目录导致构建缓慢、产物反复同步**
→ 工程移出同步目录；影子构建放 `$TMPDIR`。

**P37 双机行尾不一致**
→ `.gitattributes`：`* text=auto`、`*.sh eol=lf`、`*.bat/*.cmd eol=crlf`、图片与字体 `-text`。

**P38 发行页附件大小显示为空**
Gitee release 详情接口不返回 `assets.size`。
→ 以上传接口的返回值与本机 `stat` 为准。

**P39 先建发行版再推 tag，结果生成了轻量标签**
Gitee 在 `tag_name` 不存在时会按 `target_commitish` 自建 tag。
→ 顺序固定：先 `git push origin vX.Y.Z`（附注标签），再 `POST /releases`。

**P40 macOS 多窗口关闭非最后一个窗口必崩（1.0.29 实际发生）**
`NSWindow` 默认 `releasedWhenClosed=YES`，关窗时 AppKit release 一次；ARC strong 属性（注册表/控制器持有）再 release 一次 → 双重释放，主 runloop 排空自动释放池时 `objc_release` 野指针 SIGSEGV。只关最后一个窗口时进程随即退出，掩盖问题。
→ 所有代码创建的窗口显式 `window.releasedWhenClosed = NO`，生命周期只交给 ARC。修复已随 1.0.30 发布。

**P41 win32 手写对话框撞 SDK 宏**
控制 id 命名 `IDC_ICON` 会撞上 winuser.h 的游标宏（`MAKEINTRESOURCE` 展开成语法错误）；局部变量名 `small` 撞上 rpcndr.h 的 `#define small char`。报错行号指向自己的代码，很迷惑。
→ 私有控件 id 用产品前缀（本项目用 `ABO_*`），变量避开 `small/title/handle` 类裸名。

**P42 CI 产物里找不到构建号 stamp 字符串**
MSVC 14.52（GitHub runner）会把无人引用的内部静态 `static const char kBuildStamp[]` 当死代码剥离，`[[maybe_unused]]` + 指针引用挡不住；本机 VS2022 14.44 保留，本地测不出。guard.py 缺标记只 WARN 跳过，不阻断。
→ `extern "C"` 外部符号 + `#pragma comment(linker, "/INCLUDE:kMoteBuildStamp")` 强制保留（x64 C 符号无修饰）。客户端更新判定用编译整数值，与此字符串无关，功能不受影响。已验证：1.0.31/1.0.32 发布 preflight 均输出「✓ EXE 内构建号与参数一致」。

**P43 SysLink 控件不支持 SS_CENTER**
win32 关于对话框的版权/链接行用 `SYSLINK` 控件，加 `SS_CENTER` 样式无效，文字永远贴左边缘（1.0.30 实机发现）。
→ 发 `LM_GETIDEALSIZE`(0x165B) 取理想宽度，再 `MoveWindow` 手动居中。1.0.31 修复。

---
