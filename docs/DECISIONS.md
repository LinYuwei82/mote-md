# 决策记录（接手先读）

换机器、换人接手时先读这一页：它记录 Mote 为什么长成现在这样、哪些约束不能碰、哪些结论只是实测过的现状而非设计承诺。内容只取自本仓库的代码与文档；没有仓库依据的地方标注「未验证」。

## 一、决策时间线

### 1. 从 Qt 原生文本引擎改为「原生外壳 + 系统 WebView」

- **问题**：早期用 `QTextDocument`/自绘做编辑器（`backup/` 里留有快照），排版能力与 Markdown 语义（表格、代码块、行内标记）都要自己实现，维护成本高。
- **选择**：早期由 Qt 只做窗口、菜单、文件与打包；正文交给系统 WebView（macOS 为 WKWebView，Windows 为 WebView2），用 HTML/CSS 渲染 Markdown。
- **理由**：排版、选择、输入法、滚动交给系统内核；前端可以用成熟的 HTML/CSS 表达块结构，迭代速度远高于自绘。重构后正文层为零第三方前端依赖（无框架、无 bundler）。
- **代价**：历史 Qt 包体积较大（`libicudata` 约 32 MB、Qt 框架约 18 MB）。**2026-11-19 起 Qt 代码与打包链已整体删除**，当前为 AppKit/Win32 + 系统 WebView 的原生外壳：macOS `.app` 约 7.8 MB、DMG 约 3.2 MB（1.0.40 实测 3,219,950 字节），Windows 绿色包 zip 约 1.8 MB（1.0.40 为 1,881,457 字节）；不再受 Qt 体积制约。
- **与 Typora 的体积对比**：立项时以 Typora 作为体积参照，但仓库内没有保留当时的对比数字，**未验证**；当前可引用的只有上面这组实测值。

### 2. 行内编辑的「零位移」

- **问题**：所见即所得的行内标记（`**粗体**`、`` `代码` ``）如果渲染时把标记从 DOM 里删掉，光标偏移、`dataset.raw` 与 `textContent` 的对齐、撤销快照全部要另建映射。
- **选择**：标记字符保留在 DOM 里，用零宽 `.mk` 包裹；进入编辑态时只在光标附近显示「上标小标签」提示，正文宽度不变。
- **理由**：`dataset.raw === textContent` 这条不变量让「光标偏移 = 原文偏移」，撤销、查找、复制、选区都能直接用 DOM 的原生偏移，不需要第二套坐标系。
- **代价/降级**：做不到 Typora 那种「字里行间显示灰色标记、随光标移动淡入淡出」的效果——标记要么零宽、要么以固定小标签出现；编辑时看不到行内标记的完整原文，只能靠标签与源码模式确认。

### 3. 代码块

- **问题**：围栏（```）如果进入 DOM，会被 `textContent` 计入，破坏 `raw === textContent`；行号若放在滚动容器内，会跟着横向滚动一起跑。
- **选择**：围栏不进入 DOM（`raw` 里有，渲染时剥掉，块自带 `code` 类型表达围栏）；行号栏放在滚动容器之外，与内容同步纵向滚动。
- **理由**：围栏是块的边界信息，不需要参与文本偏移；行号固定在左侧才符合阅读习惯。
- **代价**：代码块的 `raw !== textContent`，是这条不变量的唯一例外（与表格、分隔线并列，验证脚本里显式豁免）。渲染时第一次出现滚动条会让块高少 15px，已在 `normalizeCodeScrolls()` 里用 `overflow-y` 归一化（只改 `overflow-x` 无效，横向滚动条画在纵轴空间里）。

### 4. 表格

- **问题**：表格要能「就地编辑」，但 `|` 与对齐行（`:---:`）如果作为可见字符存在，会让单元格宽度和光标位置都变复杂。
- **选择**：`|` 与对齐行以零宽标记保留在 DOM；对齐行放在一个隐藏的 `<tr>` 里。
- **理由**：编辑态可以把整张表当纯文本改，渲染态又看不到这些语法字符；对齐信息不丢，也不占版面。
- **代价**：Enter 在表格里不新增行（会破坏「一行 = 一条 raw」的对应），新增行用末格 `Tab` 或 `Cmd+Enter`；两者都在 [历史验收记录](../packaging/HISTORICAL-ACCEPTANCE.md) 的验证表里有实测记录。

### 5. 查找与替换

- **问题**：高亮如果把 `<mark>` 插进 DOM，会改变 `textContent` 与光标偏移。
- **选择**：查找高亮用覆盖层（绝对定位的矩形），不往正文里插节点；检索整篇可见文本，块与块之间按一个虚拟换行连接。块内命中允许跨文本节点，只要起点/终点都在行内格式之外，区间里的内联标记是完整结构，替换会连同它们一起换掉；起点/终点落在格式内部时拒绝。跨块命中则按文档绝对偏移改整篇源码后重建，遇到代码块/表格/分隔线边界主动拒绝。
- **理由**：覆盖层不碰模型，查找期间仍可编辑；跨块重建让合并/拆分块自然成立，同时结构边界拒绝避免把 `**`、`` ` ``、链接括号、围栏或表格列切坏。
- **代价**：跨块查询必须在查找框里显式输入换行（`⌥↩` 或粘贴多行）；行内格式内部的替换、跨结构边界的替换会明确拒绝而不是「尽力而为」（见验证表）。

### 6. 图片

- **问题**：早期用 `loadHTMLString:baseURL:` 载入页面，WebKit 把页面当成「无来源」文档，拒绝一切 `file://` 子资源，相对路径图片永远 `naturalWidth=0`。
- **选择**：把页面写成文档同目录下的隐藏临时文件（`.mote-preview-<pid>.html`），用 `loadFileURL:allowingReadAccessToURL:` 载入，并注入 `<base>` 指回文档目录。
- **理由**：只有 `loadFileURL` 才授予读取同目录子资源的权限；`baseURL` 单独给不够。
- **代价**：临时文件必须落在文档目录（授权范围要求），异常退出可能残留（已在 `.gitignore` 排除，正常退出会删除）。

### 7. 撤销

- **问题**：细粒度 diff 在前端块模型上容易与输入法、跨块选区打架。
- **选择**：整篇快照 + 绝对偏移，历史栈由前端持有；渲染态/源码模式切换不切断历史。
- **理由**：实现简单、语义可预测；快照大小对普通文档可忽略。
- **代价**：超大文档（数 MB）每次输入都序列化整篇，内存与延迟随文档线性增长，未做分块优化。

### 8. 快捷键必须注册原生菜单

- **问题**：macOS 的 NSMenu 在网页 `keydown` 之前消费 key equivalent；`Cmd+Z` 甚至会走 responder chain 的 `undo:`，绕开页面。
- **选择**：所有会在 WebView 内生效的组合键都注册成原生菜单项（macOS `NSMenuItem`，撤销/重做另接 `NSEvent` local monitor）。
- **理由**：否则「菜单里有、按了没反应」；`Cmd+Shift+Z` 还曾被匹配到「撤销」项（NSMenu 匹配字母时忽略 Shift）。
- **代价**：菜单项与前端处理逻辑要成对维护；新增快捷键必须检查与现有项是否重复（`MOTE_KEYLOG=1` 会打印全表）。

### 9. 右键菜单前的选区折叠

- **问题**：WebKit 在派发 `contextmenu` 之前就把多块选区折成光标，导致「转为」只作用到一块。
- **选择**：在 `mousedown`（右键）阶段保存 Range，`contextmenu` 时若点击块在保存范围内则恢复。
- **理由**：这是事件顺序决定的，只能在更早的事件里取快照。
- **代价**：需要自己判断「点击是否落在原选区内」，否则会把用户想单块操作的情况也强行扩成多块。

### 10. 工程迁移出 iCloud 与行尾统一

- **问题**：工程原先放在 iCloud「文稿」目录，构建产物每次都会触发同步，影子构建也被拖慢；双机协作还需要统一行尾。
- **选择**：迁到 `/Users/lin/Projects/mote`；构建统一走 Ninja preset（macOS `build/release`、Windows `build/windows`，见 `native/CMakePresets.json`）；新增 `.gitattributes`（`* text=auto`、`*.sh eol=lf`、`*.bat/*.cmd eol=crlf`、图片与字体标 `-text`）。
- **理由**：仓库与构建都离开同步目录后，打包稳定且不产生同步噪声；行尾规则让 Windows 克隆拿到 CRLF 的批处理与 LF 的脚本。
- **代价**：迁移后旧的绝对路径脚本需要改（已改）；`.gitattributes` 生效后 Windows 侧首次检出会出现行尾差异，属预期。

### 11. 多窗口：一窗一文档，外部打开走新窗口（1.0.29）

- **问题**：单窗口模型下外部打开（双击/拖放/命令行）会替换当前文档，脏内容靠保存询问兜底，但无法并行编辑多篇。
- **选择**：一个窗口一篇文档；外部打开一律新窗口；同路径已打开则聚焦既有窗口。mac 由 AppDelegate 持 `moteWindows` 注册表路由命令；win 消息循环上收 `main.cpp`、窗口注册表 + `GWLP_USERDATA` 钩子路由、单实例转发改投新窗口。撤销栈天然按窗口隔离（每窗独立前端实例）。
- **理由**：与编辑器内核「页面即文档」模型一致，隔离性最好；聚焦而非重复打开避免同文件双窗口互踩。
- **代价**：菜单状态/键监视器上收到应用级；关窗/退出要遍历注册表逐个做脏保存询问。「最近打开」存储 mac=`UserDefaults Moterecent_files`、win=`HKCU\Software\Mote`，各 10 条、最新在前、不存在置灰。
- **Fenestra macOS 外壳的退出与关窗差异（2026-12-03，`8687aca`）**：应用级退出（Cmd+Q、菜单「退出」、Dock 退出）接框架 `quit_guard`，由框架找第一个脏窗口、激活并只问「退出 / 取消」；dirty 由 `EditorController` 经 `set_window_dirty` 推入，文案由应用覆盖。普通关窗（包括关闭最后一个窗口）仍走 Mote 自己的 `windowShouldClose:`，询问「保存 / 不保存 / 取消」；最后一个窗口在保存或放弃修改后关闭并触发终止，框架随后对这次内部终止放行，不再重复弹「退出 / 取消」。**这是有意的流程分工，不是行为不一致**：窗口关闭流程（含保存与另存）归应用，应用退出确认归框架。改动此处时不要把关窗也改成 `quit_guard` 的两选一，也不要在最后窗口关闭后的终止里再次询问。

### 12. 「关于 Mote」双平台原生控件对话框（1.0.30 已发布）

- **问题**：mac 原用系统 `orderFrontStandardAboutPanel:`（只有图标+版本，过于简陋），win 完全没有关于入口。
- **选择**：mac `shell/mac/about_window.mm` 代码构建 NSWindow（无 xib）；win `shell/win/about_dialog.cpp` 手写 Win32 模态框（无 .rc 资源）。文案版式逐字对齐：图标 / Mote / 版本 x.y.z (build) / 版权 / 官网链接 / 检查更新… / 关闭。入口不进 core 命令表，走 shell 私有 id（win `kAboutCommandId=40007`）。
- **理由**：与薄壳架构一致、零额外资源、打开开销小；复用各自现成更新链路。
- **代价**：双端两处实现要人工保持文案同步（1.0.32 版权行「小图→小兔」即双端同改）。win 侧踩坑：控制 id 不能用 `IDC_*` 前缀（`IDC_ICON` 是 winuser.h 游标宏），变量名避开 `small`（rpcndr.h `#define small char`）；SysLink 超链接控件**不支持 `SS_CENTER`**（永远左对齐），需 `LM_GETIDEALSIZE` 取理想宽度后手动居中（1.0.31 修复）。
- **Fenestra 差异（2026-12-03）**：macOS Fenestra 不再走 `about_window.mm`，改用框架 `AboutOptions` 关于页（版本/构建/更新状态/诊断路径/官网/动作），入口仍叫「关于 Mote」；Windows Fenestra 复用旧壳 `about_dialog.cpp`。UI 文案不再由两处手写保持同步，macOS 侧改由 `main.mm` 的 `config.about` 配置。
- **Windows 关于页差异实机确认（2026-12-04 验收；当日裁定：接入框架 `AboutOptions`，未实施）**：`shell/win/updater_win_fenestra_flow.inc` 只替换下载/安装流程；关于入口 `app.about`（`mote_fenestra_win_menu.cpp:256`）仍路由到手写 `about_dialog.cpp`（同一文件编入旧壳与 Fenestra 两个目标，`native/CMakeLists.txt:251/:360`），版本行由 `MOTE_VERSION`/`MOTE_BUILD` 宏拼接，与 mac 端框架关于页（更新状态、诊断路径等）文案已分叉。这是 mote 壳侧选型缺口而非框架缺陷——原口径「翻转默认发布链前定」被 joint-flip 先行跳过，2026-12-04 用户裁定追认：**接入框架 `AboutOptions`（`runtime.h:149-151`），与 mac 模式对齐；`about_dialog` 退为旧壳回退通道专用**，接线/状态桥/验收判据见 [设计-Windows关于页接入框架AboutOptions](设计-Windows关于页接入框架AboutOptions.md)（已批准，落码 `b1c2ece`，待 CI 编译与 G 组真机验收）。同轮狗粮发现：框架无条件 `enable_testing()` + 全量 `add_test` 在 `add_subdirectory` 消费时污染宿主 ctest，已由 fenestra `a2aec74` 以 `FENESTRA_BUILD_TESTS`（子项目默认 OFF）修复。

### 13. 构建号 stamp 用 extern "C" + /INCLUDE 强制保留

- **问题**：1.0.29 CI 产物（MSVC 14.52）把 `static const char kBuildStamp[]` + `[[maybe_unused]]` 引用当死代码剥离，guard.py 的 BUILD_STR 二次校验降级 WARN，二进制字符串防线在 CI 产物上失效（本机 VS2022 14.44 不剥离，本地测不出）。
- **选择**：`extern "C" const char kMoteBuildStamp[]` + `#pragma comment(linker, "/INCLUDE:kMoteBuildStamp")`（x64 C 符号无修饰）。
- **理由**：/INCLUDE 是 MSVC 官方强制保留机制，链接器与 LTCG 都尊重。
- **代价**：客户端更新判定本就读编译整数值，不受影响；此改动只恢复发布校验强度。已验证：1.0.31/1.0.32 发布 preflight 均输出「✓ EXE 内构建号与参数一致」。

### 14. Windows `.md` 关联：只登记 ProgID 与 OpenWithProgids（1.0.40）

- **问题**：旧安装器尝试把自己写成 `.md` 默认程序，涉及 `UserChoice` / `UserChoiceLatest`；Windows 10/11 的默认程序保护会校验哈希，静默改写既不可靠，也会在系统里留下无效键。
- **选择**：安装器只登记独立 ProgID `Mote.md` 和 `.md` 的 `OpenWithProgids`（另加右键「用 Mote 打开」），不写 `UserChoice`；首次启动（或检测到 `.md` 仍未指向 Mote）时提示一次，并打开系统「默认应用」设置，由用户手动选择。卸载时清除 ProgID 与 `OpenWithProgids`，并清理旧版遗留的无效 `UserChoiceLatest`。
- **理由**：遵守系统默认程序机制，不依赖未公开的哈希算法；用户选择一次后即稳定生效。
- **代价**：首次需要用户手动操作一次；引导只弹一次并写 `HKCU\Software\Mote\MdAssociationGuideShown` 标记，不反复打扰。

## 二、硬约束（改动会连带破坏其它功能）

1. **零位移**：进入/离开编辑态不改变任何块的宽度与高度；标记必须零宽。
2. **`dataset.raw` 与 `textContent` 逐字相等**：代码块、表格、分隔线是显式例外（围栏/`|`/对齐行不进文本）。
3. **标记不进入选区复制**：复制出去应是 Markdown 原文，不能带出 UI 控件或提示标签的文字。
4. **块几何只在该变的地方变**：插入/转换只影响目标块高度与其下方块的位移，上方块 `top` 不变。
5. **撤销以整篇快照为单位**：任何会改 `raw` 的新交互都必须走同一条历史入口，否则一次撤销还原不了。
6. **mac NSWindow 必须显式 `releasedWhenClosed=NO`**：ARC strong 属性 + 默认 YES 会在关窗时双重释放（1.0.29 多窗口关窗崩溃即此，`87509a3` 修复）。新建窗口一律遵守。

## 三、已知未解决 / 待验证 / 设计取舍

- **Windows 拖放边界**：多文件、跨目录等情形未在 Windows 上逐项实测（见 `docs/release-notes-0.3.0.md`）。
- **仅 arm64**：未做 x86_64 与通用二进制。
- **输入法与物理按键**：中文/五笔组合态、长按连发速率、触控板手势只能人工确认，自动化只覆盖到 ASCII 与单次按键。
- **跨块查找需要显式换行**：**设计取舍**（见 §二 决策 5）——块与块之间按一个虚拟换行参与检索，查询需用 `⌥↩` 或粘贴多行输入换行；单命中可以跨行内标记，但边界落在格式内部时替换拒绝；跨代码块/表格/分隔线的替换主动拒绝，避免把围栏或表格列切坏。
- **目录在源码模式隐藏**：设计取舍（源码模式显示纯文本时 TOC 无意义）。
- **Typora 体积对比数据缺失**：仓库内无存档，**未验证**。
- **Fenestra Windows 实机验收矩阵全绿（2026-12-04）**：`MoteFenestraWin` 已进 `ci.yml` 的 `windows-fenestra` 回归网（2026-12-04 起：构建 + 三项单测 + 产物冒烟 + `MOTE_BUILD` stamp 断言），guard 1.3.0 起有 `--win-update fenestra` 产物门禁；发布机实机验收 A–F 六组全部通过（黄金路径 1.0.40→新壳静默升级、负样本拒装、信封缺失回退、绿色版整树自换、升级后冒烟、同版本不误报），详见 [实机验收-Windows-Fenestra-2026-12-04](实机验收-Windows-Fenestra-2026-12-04.md)。
- **默认发布链 joint-flip 已执行（2026-12-04，代码 `79ec891`）**：Windows 发布默认形态 `legacy`→`fenestra`，按批准设计（[设计-joint-flip-windows默认发布链翻转](设计-joint-flip-windows默认发布链翻转.md)）联动同笔完成——`release-windows.yml` 构建目标 + Fenestra 检出 + `-WinUpdate` 由 input `shell` 同源决定（默认 fenestra，`legacy` 仅回退通道）；`WIN_UPDATE_MODE`/`-WinUpdate` 脚本默认翻转；`package_windows.ps1` 的 `-SourceExe` 按 `CMakeCache` 壳形态自适应；publish 脚本新增构建缓存形态一致性断言（guard 的 loader 门禁分不出壳形态，错配自此变红）。决策点：发布 pin 维持 `05962bdf…`（验收矩阵基线，`a2aec74` 的 ctest 门控走常规 bump），pin 单一事实来源 `tools/release/FENESTRA_REF.txt`，首个 Fenestra 正式版为 `1.0.41 + 38`（tag `mote-v1.0.41+38`，flip commit 未动 VERSION/BUILD.txt）。验证：发布机 fenestra 缓存重打包 + 默认 dry-run 绿、`-WinUpdate legacy` 负样本红、`test_release_scripts` 22 项含 5 项 flip 静态锁。
- **绿色包尺寸上限按壳形态（2026-12-04）**：实机验收 A 组唯一红项——Fenestra 绿色包实测 2,207,522 字节，超旧壳标定的 2 MB 目标门禁。决策：`package_windows.ps1` 按 `CMakeCache` 的 `MOTE_FENESTRA_SHELL` 取 zip 目标（ON → 2.5 MB，否则 2 MB），`-ZipTargetMB` 显式覆盖；exe + loader ≤ 3 MB 不变。详见 [设计-绿色包尺寸上限按壳形态](设计-绿色包尺寸上限按壳形态.md)。
- **Fenestra macOS PDF 版式已对齐旧壳**：Fenestra 已改为与旧壳共用 `pdf_export.mm`，不再走框架整页 `export_pdf`。2026-12-03 用同一份欢迎文档复验：5 页 A4，页边距、正文字体/字号、代码字体、表格与图片分页均与旧壳一致，逐页渲染像素一致；空文档、120 行长表格、200×4000 超大图片三类边界用例也与旧壳逐像素一致。详见 [PDF 版式对比](PDF版式对比-Fenestra-vs-旧壳-1.0.40.md)。
- **旧 Sparkle 客户端不能无感迁移**：已安装 1.0.40 旧壳的用户需要手动下载安装，不会自动升级；旧壳不能保证识别 Fenestra 的 zip/签名信封，必须手动下载新 DMG 覆盖安装。

> 已解决（从本节移除）：
> - ~~Ad-hoc 签名、未公证~~ — 1.0.6 已切换 Developer ID 签名 + Apple 公证 + stapler，首次打开不再需右键放行。

## 四、分支命名与归属

- **平台专属工作**用 `win/<主题>`、`mac/<主题>`。平台专属文件包括 `shell/win/*`、`shell/mac/*`、`shell/fenestra_mac/*`、`shell/fenestra_win/*`、`modules/update-fenestra/*`、`tools/package/package_macos.sh`、`tools/package/package_fenestra_macos.sh`、`tools/package/package_windows.ps1`，以及 `packaging/` 下的安装包资源（`build_installer.ps1`、`mote.iss`、`macos/` 等）。
- **共享代码**（`core/*`、`resources/web/src/*`（含 `css/`）、`native/CMakeLists.txt`、`resources/` 其余内容）的改动可以落在任一功能分支上，但提交信息里要写明「共享层」。
- 一条分支上如果混入了另一平台机器的提交，**合并前在 PR 描述里注明**，不通过改写历史来「纠正」。
- **现状记录（2026-11-11）**：`mac/clipboard` 上除 Mac 侧三笔外，还包含 Windows 机器提交的 `64c8780`、`aa561f9` 两笔共享层修复；内容不涉及 Windows 专属文件，按上述规则处理、不改写历史。

### 生效范围

本节自本提交起生效，不追溯既往：早于本节的提交不要求补写「共享层」，也不要求补建 `win/*` 分支。

- **豁免一**：`mac/clipboard` 的 `ec6d40f`、`7816b7f`、`78f9b79`、`64c8780`、`aa561f9` 五笔未标注「共享层」，不改写历史。
- **豁免二**：`v0.3.0` 及之前的 Windows 专属改动（当时的 `webview_win*`、`Mote.pro` 的 `win32` 作用域、Windows 打包脚本，如 `526904c`、`780d307`、`db1e4b5`、`54df37e`、`378df1d` 等）直接落在 `main`，不追补分支；相关文件已随 Qt 路径删除，此处仅为历史路径。
- 从下一次 Windows 专属改动起，须新开 `win/<主题>`；共享层改动落在任一功能分支时，须在提交信息写「共享层」。

## 五、0.3.1 的 tag 与后续改动归属（历史）

> 2026-12 起新发布的 tag 统一为 `<project>-v<semver>+<build>`（版本读 `VERSION.txt`、构建号读 `BUILD.txt`；
> `tools/release/release_tag.py create --push`）。本节记录的是旧 `v0.3.1` tag 的处理，不再作为新 tag 规则。

- **`v0.3.1` 保持现状（2026-11-11 决定）**：tag 为 annotated，指向 `bbc0369`；当时 `main` 的 HEAD 是 `c2a3afb`，两者只差发行说明里 macOS 校验值的大小写（纯文档改动，产物零差异）。因此不删除、不重打、也不把 tag 挪到 `c2a3afb`——已发布的引用不轻易改写。
- **`mac/clipboard-followups` 留到 0.3.2**：该分支上的 `a9f0aa9`（复制保留行内代码反引号）与 `35205c8`（多行粘贴保留换行）是 0.3.1 打包之后的新改动，不并入 0.3.1，也不在 `v0.3.1` 覆盖范围内，待下个版本一并发布。

## 六、Fenestra 外壳迁移交接快照（2026-12-03）

> 本节是带时间戳的工作区事实，不是长期架构承诺；后续提交、合并或发布后应重新核对，不能把本快照当作最新状态。

- **分支与 HEAD**：`refactor/fenestra-shell`。首次核对时 HEAD 为 `e0bf992`；本次文档提交前 HEAD 为 `2bc8867`（`fix(mac): 为 Fenestra 更新接入 NSURLSession`），与 `origin/refactor/fenestra-shell`（`c8549da`）相差 2 个提交（本地领先）；本轮文档改动在它之上另行提交。
- **相对 `main` 的规模**：`2bc8867` 时 `origin/main...HEAD` 为 54 个文件、7,558 行新增、207 行删除。主要包括 Fenestra macOS/Windows 外壳、开发态 Vite/IPC 适配、Fenestra 更新链接入、打包脚本与测试。该数字只描述当时差异，不代表全部迁移已验收或可发布。
- **未提交内容**：文档核对开始时工作区干净（`shell/mac/updater.mm` 已由 `2bc8867` 提交），仅 `docs/Mote-重构前体检-结论.md` 为未跟踪文件，该文件在本轮文档提交中一并加入。核对期间另一会话又修改了 `tools/release/guard.py`、`tools/release/guard.sha256`、`tools/release/publish_macos.sh`（Fenestra 发布校验），本轮文档提交未包含这三个代码文件；继续重构前仍须重新读取 `git status`，不能按旧 diff 覆盖其他会话的新改动。
- **worktree 登记**：`/private/tmp/mote-save-verify`（`8e8746f`）、`/private/tmp/mote-sparkle-before-size`（`c1bece3`）为 detached HEAD；`/private/tmp/mote-verify`（`e0bf992`）标记为 `prunable`；`/Users/lin/Documents/Trae-CN/temp_20261203_76/mote-sparkle-split`（`macmini/sparkle-split`，`8e8746f`）为另一检出。本次只记录，未执行 `worktree prune`，也未删除任何临时目录。
- **验证边界**：本次只执行 Git 只读核对与文档补写，没有重新编译、运行测试、做双平台真机交互或发布验证，因此不得据此宣称 Fenestra 迁移已经全量通过。

