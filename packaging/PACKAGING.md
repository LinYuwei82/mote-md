# Mote · 打包与交付说明

本工程是一个 C++20 原生薄外壳（macOS：AppKit + WKWebView；Windows：Win32 + WebView2）的
Markdown 查看/编辑桌面程序，不链接 Qt。
本文档说明打包方式、产物位置，以及在两个平台上的实际执行情况。

| 平台 | 状态 | 产物 |
| --- | --- | --- |
| macOS 旧壳（本机，已执行） | 已完成并验证 | `dist/Mote-macOS-native.zip`（内含 `.app`）、`dist/Mote-macOS-native-<版本>.dmg` |
| macOS Fenestra（当前发布链） | 已完成并验证 | `dist/Mote-Fenestra-macOS-native-<版本>.dmg`、同名 `.zip`（顶层仅 `MoteFenestra.app`） |
| Windows（由 Windows 机器执行） | 已构建并校验，本机未复现 | `dist/Mote-Windows.zip` |

> 本机为 macOS，Windows 产物由 Windows 机器按第 6 节的脚本构建并校验，
> 本机未重复执行该流程。
>
> 第 1.4 节及 [HISTORICAL-ACCEPTANCE.md](HISTORICAL-ACCEPTANCE.md) 是 **Qt 构建时代**（2026-11-10 前后）的实测记录，保留作历史；
> Qt 构建路径已在 2026-11-19 删除，当前打包方式以 1.1–1.3 与第 6 节为准。

---

## 1. macOS：已实际执行并验证

### 1.1 环境

- macOS 14 及以上（Apple Silicon，arm64）；更早的系统未经测试
- Xcode Command Line Tools（提供 `codesign`、`strip`）
- CMake 3.25+（`native/` 是唯一的构建入口）
- 不需要额外 SDK：WebKit、AppKit 都由系统提供
- 工程目录：`/Users/lin/Projects/mote`（不在 iCloud 同步范围，避免每次构建都触发同步）

### 1.2 一键打包

```bash
bash tools/package/package_macos.sh          # 只产出 zip
bash tools/package/package_macos.sh --dmg    # 额外产出一个拖拽安装式 DMG
```

脚本依次完成：

1. 在仓库内 `build/release/` 做 Release 构建（每次打包前清空重建）；签名/打包暂存在
   `$TMPDIR`，避免工程位于 iCloud「文稿」目录时 FinderInfo 扩展属性导致 `codesign`
   报 `resource fork, Finder information ... not allowed`；
2. `cmake -S native --preset macos-release` + 构建（Release，C++20）；
3. 依赖自检：可执行文件不得链接 Qt；
4. `strip` 调试符号、删除包内指向 `/opt/homebrew`、`/usr/local` 的 rpath、
   清理扩展属性并做**全包外部路径自检**；
5. **Developer ID 签名 + 公证**（找不到证书时 fallback 到 ad-hoc，见 1.5）；
6. 在临时目录组装 `Mote-macOS-native/`（含 `.app`、`samples/` 与字体授权 `licenses/`）
   并 `ditto` 压缩成 zip；
7. 带 `--dmg` 时，再组装一个只含 `Mote.app` 与 `Applications` 替身的暂存目录，
   用 `hdiutil create -format UDZO -fs HFS+` 打成 `Mote-macOS-native-<版本>.dmg`。

当前 macOS 发布链已切 Fenestra，使用另一个脚本（需要本机 Fenestra 仓库）：

```bash
MOTE_FENESTRA_ROOT=/path/to/fenestra bash tools/package/package_fenestra_macos.sh
# 产物：dist/Mote-Fenestra-macOS-native-<版本>.dmg
#       dist/Mote-Fenestra-macOS-native-<版本>.zip（顶层仅 MoteFenestra.app）
```

该脚本同样要求 Developer ID + notarytool，额外拒绝 Sparkle.framework / `SUFeedURL` /
`SUPublicEDKey`，并在 stapling 后生成 zip。旧 `package_macos.sh` 仅保留为 Sparkle 回滚 target。

### 1.3 产物

```
dist/Mote-macOS-native.zip
└── Mote-macOS-native/
    ├── Mote.app/                   # 只含系统框架，无第三方运行时
    ├── licenses/
    │   ├── JetBrainsMono-OFL.txt             # 内置代码字体的 SIL OFL 授权
    │   └── LICENSE-AGPL-3.0.txt              # 项目自身的 AGPL-3.0 全文
    └── samples/
        ├── welcome.md
        └── sample-diagram.png

dist/Mote-macOS-native-<版本>.dmg
└── Mote（挂载后的卷）
    ├── Mote.app                    # 与 zip 里同一个 app
    └── Applications -> /Applications          # 拖进去即安装
```

- 当前旧壳体积（1.0.40 实测）：带 `Sparkle.framework` 时 `.app` 约 7.8 MB、DMG 3,219,950 字节；
  缺 framework 时 `.app` 约 2 MB、DMG 约 750 KB（1.0.4 历史残缺包：应用内更新退回浏览器下载）。
  打包前请把 framework 放到 `resources/`，否则旧壳 `MOTE_RELEASE_BUILD=ON` 构建会失败。
  Fenestra 包体积未沿用这组数字，以 `package_fenestra_macos.sh` 当次产物为准。
- 可执行文件架构：`arm64`（Apple Silicon 原生，Intel 机器不可直接运行）
- Bundle ID：`com.mote.Mote`
- 版本号读自仓库根 `VERSION.txt`，由 CMake 填进 `Info.plist`

### 1.4 干净环境验证（已实际执行）

> 说明：1.4–1.14 的验证记录产生于 **Qt 构建时代**（Qt 外壳 + `src/` 实现）。
> 2026-11-19 起 Qt 构建路径已删除，产物统一由 `native/` 的 AppKit + WKWebView 外壳产出；
> 这些记录保留作历史，当前口径见 1.1–1.3 与 README。

把 zip 解压到全新临时目录 `/tmp/clean-test`，在**不设置任何 Qt 环境变量**的终端里
直接启动 `.app` 内的可执行文件，并使用 `samples/welcome.md` 验证：

| 验证项 | 结果 | 说明 |
| --- | --- | --- |
| 解压 | 通过 | `ditto -x -k` 解压，结构完整 |
| 外部依赖 | 通过 | 扫描包内所有 Mach-O，无 `/opt/homebrew`、`/usr/local` 绝对依赖 |
| 签名校验 | 通过 | `codesign --verify --deep --strict` 无输出 |
| 双击启动 | 通过 | `open Mote.app`（等同 Finder 双击）正常启动 |
| 文件对话框打开 | 通过 | `Cmd+O` → 前往文件夹 → 选中 `samples/welcome.md`，标题、正文、目录同步更新 |
| 渲染 | 通过 | 标题/段落/粗斜体/列表/代码块（等宽+浅底）/表格（边框+表头）/图片均正常 |
| 代码高亮 | 通过 | `samples/welcome.md` 内 C++、Python、JavaScript、JSON、HTML、Shell、SQL、CMake 代码块分别按语言着色：关键字红、字符串深蓝、注释灰、数字蓝、函数紫、类型棕；**每个代码块的首行也正常着色**（见 1.9） |
| 代码字体 | 通过 | 代码块为随包内置的 JetBrains Mono **Light(300)**，行内代码为 Regular；均无需系统安装。字体加载失败时回退 Menlo / SF Mono / 系统等宽，已临时屏蔽加载实测无方块、无报错 |
| 代码块行号 | 通过 | 行号在左侧独立栏、右对齐，弱化灰色；与逻辑行一一对应，长行横向滚动时不重复编号；选中复制不带行号（见 1.9） |
| 行号分隔线 | 通过 | 行号与代码之间有 1px 浅灰竖线，随缩放比例移动，纵向从内容区上端贯穿到下端，不溢出浅灰底 |
| 字号与字重 | 通过 | 正文 16.5pt、PingFang SC ExtraLight；标题 Bold/DemiBold 层级清晰；工具栏、目录侧栏、状态栏同步放大，未出现比例失调 |
| 代码块行距 | 通过 | 行高 145%、末行 112%，背景由 frame 承载无断层；首行距顶 14pt、末行距底 15.5pt（详见 1.8） |
| 字体重叠排查 | 通过 | 100% / 121% / 260% 三档渲染中英混排样张，正文、各级标题、行内代码、代码块、表格、TOC、编辑区均无字符挤压或上下行粘连（原生 2× 截图逐处核对） |
| 无标识代码块 | 通过 | 未写语言标识的围栏只保留等宽字体与浅灰底，不做任何着色 |
| 编辑模式 | 通过 | `Cmd+E` 后为纯文本（无高亮），再切回预览时代码高亮与缩放比例都保持 |
| 图片相对路径 | 通过 | 以 md 所在目录为基准解析 `sample-diagram.png` |
| 目录（TOC） | 通过 | 自动生成多级目录；点击「支持的排版元素」后正文跳转到该章节 |
| 滚动 | 通过 | PageDown 正常滚动 |
| 缩放 | 通过 | `Cmd+=` 两次后状态栏显示「缩放：121%」，字号变大且左侧目录/工具栏布局不变 |
| 编辑 | 通过 | `Cmd+E` 切到源码编辑（等宽字体），工具栏「编辑」高亮 |
| 保存 | 通过 | 粘贴内容后 `Cmd+S`，磁盘文件内容确认已写入，状态栏提示「已保存：…」 |
| 运行输出 | 通过 | 标准输出/错误为空，无 Qt 插件或库加载报错 |
| 大文档打开 | 通过 | 170 KB / 4521 块 / 76 个代码块的真实文档副本，打开到可交互约 0.12 s（优化前 7.97 s），详见 1.6 |

验证结论：**macOS 包可以解压后直接双击运行，无需安装 Qt，也无需配置环境变量。**

### 1.5 macOS 使用注意事项

- **首次打开**：1.0.6 起发布包使用 Developer ID 签名 + Apple 公证 + stapler，正常双击即可。
  当前 `package_macos.sh` 与 `package_fenestra_macos.sh` 都把证书与 notarytool 凭据作为硬性前提，
  没有 `--skip-sign` / `--skip-notarize` 旁路。仅早期 ad-hoc 历史包仍可能需要右键「打开」或：
  `xattr -dr com.apple.quarantine /path/to/Mote.app`（DMG 分发见 1.14）。
- **文件与文件夹权限**：打开位于「文稿」「桌面」「下载」等受保护目录中的 md 时，
  macOS 可能弹一次「想访问…文件夹」的授权框，允许即可（系统行为，与程序无关）。
- **架构**：仅 arm64。要支持 Intel Mac，需要在 Intel 机器或 `arch -x86_64` 环境下
  用同一脚本重新构建（或改用通用二进制方案）。
- **改名后显示名仍是旧的（LaunchServices 缓存）**：应用已从「Markdown 查看器」更名为
  Mote（`CFBundleName`/`CFBundleDisplayName`/`CFBundleExecutable` 均为 `Mote`，
  Bundle ID 为 `com.mote.Mote`）。若 Finder、程序坞或「打开方式」里仍显示旧名，
  是 LaunchServices 缓存导致的，按以下顺序处理：
  1. 删掉旧的 `.app`（尤其是还留在「下载」「桌面」里的旧副本），只保留 `dist/` 里新解压的 `Mote.app`；
  2. 刷新缓存：`/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f /path/to/Mote.app`；
  3. 必要时 `killall Dock`（或注销/重启）让程序坞重建；
  4. 只重新打包不改 Bundle ID 时也会命中缓存，以上步骤同样适用。
- 更换图标后重新生成资源：`python3 tools/make_icon.py`（仅用 Python 标准库 +
  macOS 自带 `iconutil`）。

### 1.6 打开性能（本机实测）

测量样本（均为副本，未改动原件）：

- 小文档：`resources/samples/welcome.md`，3.9 KB / 123 个块。
- 大文档：一份真实的学习记录 170 KB / 4946 行 / 4521 个块 / 76 个代码块
  （C++、Bash、Python、CMake），打开后文档高度约 79,000 px。

| 阶段 | 小文档 | 大文档（优化前） | 大文档（优化后） |
| --- | --- | --- | --- |
| 读文件（含 UTF-8 解码） | 0 ms | 1 ms | 1 ms |
| `setMarkdown` | 0 ms | 87 ms | 12 ms |
| 表格样式 | 0 ms | **4085 ms** | 13 ms |
| 代码高亮 | 0 ms | **3795 ms** | 19 ms |
| 生成目录 | 3 ms | 0 ms | 10 ms |
| 完整排版 | 0 ms | 0 ms | 63 ms |
| **openFile 合计** | **19 ms** | **7969 ms** | **119–129 ms** |

结论与做法：

- 瓶颈不在 Markdown 解析（87 ms），而在**文档一直挂在 `QTextBrowser` 上**：
  表格样式与高亮会产生上万次 `setFormat` / `mergeCharFormat`，每次都会连带触发
  整个长文档的重排，单次约 1 ms，累计近 8 秒。
- 修复：预览文档先在**脱离视图**的 `QTextDocument` 里完成 `setMarkdown`、样式与高亮
  （同时关闭撤销栈），最后用一次 `setDocument()` 交给控件；视觉与功能不变。
- 大文档打开耗时 7.97 s → 0.12 s（约 63×），小文档 19 ms → 4–5 ms；
  优化后的首帧绘制约 2 ms。样本不含图片，含相对路径图片的 `welcome.md` 已验证正常。
- 复测方法：设置环境变量 `MDVIEWER_TIMING=1` 启动程序（或 `open --args`），
  终端会按段输出 `TIMING ...` 耗时，取消该变量即无任何输出。

### 1.7 字体与字号

| 用途 | 字体 | 字号 / 字重 |
| --- | --- | --- |
| 正文 | PingFang SC | 16.5pt / ExtraLight(200) |
| 一级 / 二级标题 | PingFang SC | 1.62× / 1.4× 基准，Bold |
| 三级及以下标题 | PingFang SC | 1.22× / 1.12× / 1.02× 基准，DemiBold |
| 代码块、行号 | JetBrains Mono（随包内置） | 代码块 0.92× 基准，**Light(300)**；行号 0.92×0.86 基准，Light |
| 行内代码 | JetBrains Mono（随包内置） | 0.92× 基准，Regular |
| 编辑区源码 | 系统等宽字体（macOS 为 Menlo） | 0.95× 基准，Regular |
| 工具栏 / 目录 / 状态栏 | 沿用系统字体 | 16px / 14pt / 12pt |

- **为什么要显式指定 PingFang SC**：macOS 的系统默认字体 `.AppleSystemUIFont` 没有中文字面，
  仅对默认字体设置 Light/Thin 时，中文仍回落到 PingFang Regular，笔画粗细完全不变。
  指定字体族后再取 ExtraLight 才真正变细。
- **「细三分之一」的实际情况**：字重档位无法精确量化，实测（文本渲染到白底后统计墨量）
  Regular 100% / Light(300) 约 81% / ExtraLight(200) 约 59% / Ultralight 约 44%。
  最终选 ExtraLight(200)，比原稿约细四成，**没有做到精确的三分之一**。
- **代码字体随包分发**：`resources/fonts/` 内为 JetBrains Mono 官方 v2.304 的
  Light / Regular / Bold 三个字重与 `OFL.txt`，通过 qrc 编入可执行文件，启动时用
  `QFontDatabase::addApplicationFont` 注册；用户机器无需预装。
- **代码块改用 Light 的原因**：等宽字体的 Regular 在 15pt 上下墨量比正文
  PingFang SC ExtraLight 更重，代码块显得「粗」。改用随包的真实 Light 字面后，
  实测同一串字符的墨量比 Regular 低约 9%（`Hamburgefonstiv 0123456789` 像素覆盖率），
  笔画变细但未发虚；字重来自字体文件本身，不是 Qt 合成。字号与行距保持原值不变。
- **回退顺序**：JetBrains Mono → Menlo → SF Mono → 系统等宽。实测屏蔽字体加载后
  代码块自动落到 Menlo，无方块字、无字体缺失报错。
- **缩放**：`Ctrl/Cmd+=`、`Ctrl/Cmd+-` 以 1.1 倍步进，`Ctrl/Cmd+0` 回到 100%（即 16.5pt）；
  范围 0.6–2.6 倍，对应正文 9.9–42.9pt。代码块、标题、行内代码都按同一缩放下发，
  界面（工具栏、目录、状态栏）不随文档缩放变化。

### 1.8 代码块行距与背景

- **行距**：代码块每行行高取 145%（`QTextBlockFormat::ProportionalHeight`），
  实测行距由 20px 提到 29px（约 1.44 em），画面明显不再「挤」。
  **末行单独收回 112%** —— Qt 的比例行高把额外空间全部加在行框下方，
  末行若也用 145%，浅灰底下方会比上方空出约 7pt，形成「上紧下松」。
- **背景由 frame 承载**：Markdown 代码块在 Qt 里是「一行一个 block」，
  逐块上背景时一旦拉开行距，背景矩形之间会露白缝（实测 132% 就会出现条纹）。
  现在先把连续代码行整体收进一个 `QTextFrame`（背景 `#f4f6f8`、padding 10、
  上下外边距 8），行距只作用于块，背景始终连续。
- **上下留白**：frame padding 10 对称，实测首行距顶 14pt、末行距底 15.5pt（100% 缩放）。
- **行内代码与正文未受影响**：正文仍是 148% 行距，行内代码只换字体不改行高；
  同一份文档在改动前后的段落行位置逐像素一致（591–626、662–693）。
- **表格单元格补空块**：Qt 的 Markdown 导入在「表格紧跟代码块」时会给单元格多塞
  一个空块，导致该格比同行高出半行（看起来像首行下沉）。`styleTables` 里会清掉
  「首块为空且有后续块」的单元格空块，表格行高恢复一致。

### 1.9 代码块行号

- **行号不进文档**：行号由 `PreviewView`（`src/previewview.*`，`QTextBrowser` 子类）
  在 `paintEvent` 里按行框几何绘制。它不属于 `QTextDocument` 的文本，因此不参与排版，
  也就不会破坏等宽对齐、行距和背景；同时**选中/全选复制时不会带进剪贴板**
  （实测选中整个代码块后 `pbpaste` 只有代码，没有行号）。
- **逻辑行对齐**：代码块是 `nonBreakableLines`，长行不折行、只做横向滚动，
  一个 block 就是一个逻辑行号；基线取首行 `QTextLine::ascent()`，与代码共用同一条基线。
  横向滚动时行号、分隔线随代码一起平移，不重叠、不重复。
- **行号栏**：宽度按该代码块总行数的位数预留（至少两位），同一块内所有行同宽；
  数字右对齐，右侧留 3 个空格、左侧 1 个空格的净距（都以行号字体的空格宽为单位，
  随缩放自动成比例）。颜色 `#9aa3ad`，字号为代码的 0.86×，不抢代码的视觉重点。
- **分隔线**：行号与代码之间画 1px 浅灰竖线（`#d9dee4`），横向位置由行号字体空格宽
  推算，缩放时同步移动；纵向取代码 frame 的内容区
  （`frameBoundingRect` 去掉 margin 与 padding），从首行上端贯穿到末行下端，
  既不缺一截也不溢出浅灰底。
- **首行修复**：`wrapCodeBlocks` 把代码片段插入 frame 时，片段首块的块格式会被
  frame 预留的空块覆盖，导致每个代码块第一行丢失 `nonBreakableLines` 与
  `BlockCodeLanguage`（表现为首行是正文字体、不着色、行距偏紧）。插入后补回原块格式，
  首行现在与其余行完全一致（等宽字体、Light、语法高亮、行号、145% 行距）。
- **与既有方案共存**：代码块行距 145%/末行 112%、frame 背景与 padding 10 均未改动；
  行号栏通过 block 左外边距让出，背景仍由 frame 承载；表格紧跟代码块的单元格修复
  未改动，回归验证通过。

### 1.10 历史架构与逐项验收记录

Qt 外壳时代的新架构打包、快捷键回归、任务列表/字数/深色模式、链接/导出/目录与 DMG 分发记录已移至 [HISTORICAL-ACCEPTANCE.md](HISTORICAL-ACCEPTANCE.md)。

---

## 2. Windows：脚本已提供，**需在 Windows 机器上执行**

> 本节所有内容均为操作说明。当前 macOS 机器无法编译 Windows 程序，
> `Mote.exe` 与 `Mote-Windows.zip` 需在 Windows 机器上构建产出。
>
> 从 macOS 搬迁到 Windows 的分步操作见 **[WINDOWS-FROM-MACOS.md](WINDOWS-FROM-MACOS.md)**；
> 从零装机（Build Tools 组件、WebView2 SDK、验证命令）见
> **[docs/windows-native-build-setup.md](../docs/windows-native-build-setup.md)**。

### 2.1 前置条件

1. Windows 10/11 x64。
2. Visual Studio 2022 生成工具（含「使用 C++ 的桌面开发」）与 Windows SDK，
   并从开始菜单打开 **「x64 Native Tools Command Prompt for VS 2022」**。
3. CMake ≥ 3.25、Ninja。
4. WebView2 SDK：`WEBVIEW2_SDK` 指向 NuGet 包解出的 `pkg` 目录。
5. WebView2 Evergreen Runtime（Win11 一般自带；缺失时从微软官网安装）。

### 2.2 一键打包（推荐）

在项目根目录的 PowerShell 中执行：

```powershell
$env:WEBVIEW2_SDK = "C:\dev\webview2sdk\pkg"
cmake -S native --preset windows-release
cmake --build build/windows
powershell -ExecutionPolicy Bypass -File tools\package\package_windows.ps1
```

脚本会：

1. `cmake --build` 构建 Release（`-SkipBuild` 跳过编译，`-BuildDir` 指定构建目录）；
2. 清理并新建 `dist\Mote-Windows\`；
3. 复制 `Mote.exe` 与 `WebView2Loader.dll`；
4. 复制 `web\`、`fonts\`、`samples\` 与 `licenses\`；
5. 自检：产物内不得出现 `Qt6*.dll` 与 `platforms\qwindows.dll`，`dumpbin /dependents`
   只允许系统 DLL（`api-ms-*` 放行）与 `WebView2Loader.dll`；
6. `Compress-Archive` 压成 `dist\Mote-Windows.zip`。

产物结构：

```
dist\Mote-Windows\
├── Mote.exe
├── WebView2Loader.dll
├── web\                    （editor.html / editor.css / editor.js）
├── fonts\JetBrainsMono-Light.ttf
├── licenses\JetBrainsMono-OFL.txt, LICENSE-AGPL-3.0.txt
└── samples\welcome.md, sample-diagram.png
```

### 2.3 可选：打安装包

绿色包就绪后，用 Inno Setup 6 打一个按用户安装的 `setup.exe`（版本号读仓库根 `VERSION.txt`）：

```powershell
powershell -ExecutionPolicy Bypass -File packaging\build_installer.ps1
# 产物：dist\Mote-Setup-<版本>.exe
```

脚本会校验绿色包里运行必需的文件齐全、不含 Qt 产物，再调用 `ISCC.exe` 编译
`packaging\mote.iss`；发布时 `publish_windows.ps1` 检测到该文件就一并上传，
不存在则只发绿色包。

安装版带一个可选的 **WebView2 安装任务**：目标机器没装 Runtime 时，任务页出现
「安装 Microsoft Edge WebView2 Runtime」并默认勾选；安装前从微软官方 fwlink 下载
Evergreen 安装器，安装阶段以 `/silent /install` 静默执行（按机器安装，会请求一次
管理员权限）。下载失败或用户取消授权不会阻断 Mote 安装，安装结束时会再提示一次
并给出下载地址；已装 Runtime 的机器看不到该任务，静默升级也不会额外联网。

### 2.4 手动逐步执行（不用脚本时）

```powershell
$env:WEBVIEW2_SDK = "C:\path\to\Microsoft.Web.WebView2\pkg"
cmake -S native --preset windows-release
cmake --build build/windows

mkdir dist\Mote-Windows
copy build/windows\Mote.exe dist\Mote-Windows\
copy build/windows\web dist\Mote-Windows\web -Recurse
copy build/windows\fonts dist\Mote-Windows\fonts -Recurse
copy "$env:WEBVIEW2_SDK\build\native\x64\WebView2Loader.dll" dist\Mote-Windows\
mkdir dist\Mote-Windows\samples
copy resources\samples\welcome.md dist\Mote-Windows\samples\
copy resources\samples\sample-diagram.png dist\Mote-Windows\samples\
mkdir dist\Mote-Windows\licenses
copy resources\fonts\OFL.txt dist\Mote-Windows\licenses\JetBrainsMono-OFL.txt
copy LICENSE dist\Mote-Windows\licenses\LICENSE-AGPL-3.0.txt
Compress-Archive -Path dist\Mote-Windows -DestinationPath dist\Mote-Windows.zip -Force
```

然后在干净 Windows 机器上解压 zip，双击 `Mote.exe`，按第 3 节清单逐项确认。

### 2.5 Windows 注意事项

- **静态 CRT**：CMake 用 `/MT` 链接 MSVC 运行库，目标机器不需要额外安装
  VC++ Redistributable。
- 程序图标与文件版本由 CMake 从 `shell/win/app.rc.in` 生成 `app.rc` 后编译进 exe，
  图标取自 `resources/win/app.ico`，版本号取自仓库根 `VERSION.txt`，都不需要手工同步。
- WebView2 运行时由目标机器提供（Evergreen），绿色包不随包分发；缺运行时时应用会提示安装。
  安装版提供可选安装任务，缺运行时时可代下载并静默安装（详见 2.3）。
- 未做代码签名，SmartScreen 可能提示「Windows 已保护你的电脑」，
  点「更多信息 → 仍要运行」即可。

---

## 3. 交付前自检清单（两个平台通用）

- [ ] 解压后直接双击启动，无「缺少 DLL / WebView2 运行时」报错
- [ ] 打开 `samples/welcome.md`：标题、列表、代码块底色、表格边框、图片均正常
- [ ] 代码块按围栏语言着色（关键字/字符串/注释/数字/函数/类型名），无语言标识的代码块保持纯文本
- [ ] 代码块与行内代码使用 JetBrains Mono 字形（不需系统预装），包内 `licenses/` 含 OFL 授权
- [ ] 代码块行距明显宽于正文行内代码，浅灰底连续无白缝，上下留白大致对称
- [ ] 代码块左侧有行号栏与 1px 浅灰分隔线，行号与代码逻辑行一一对应；长行横向滚动、缩放时编号不重复、分隔线不缺失
- [ ] 选中代码块复制，剪贴板内容不含行号
- [ ] 正文字号 16.5pt、字重偏细，标题 Bold/DemiBold 仍与正文有明显层级差
- [ ] 左侧目录层级正确，点击可跳转，滚动时当前标题高亮
- [ ] 缩放正常（macOS 为 `Cmd+=` / `Cmd+-` / `Cmd+0`，100% 即 16.5pt，范围 0.6–2.6），侧栏布局不受影响
- [ ] 源码模式（macOS 为 `Cmd+E`，备选 `Cmd+/`）可在整篇 Markdown 与所见即所得之间切换，切换后撤销历史与未保存标记仍连续
- [ ] 修改后保存（macOS 为 `Cmd+S`），重新打开文件内容已更新；关闭时有未保存提示
- [ ] 拖拽 `.md` 文件到窗口可打开；`Ctrl+O` 文件对话框可打开
- [ ] 新建（macOS 为 `Cmd+N`）得到空白文档，标题「未命名 - Mote」，目录/查找/缩放已复位；有未保存修改时先问「保存 / 不保存 / 取消」
- [ ] 大文档（数百 KB、含大量代码块）打开无长时间卡顿，可交互时间在 0.2 s 量级（见 1.6）
- [ ] 任务列表 `- [ ]` / `- [x]` 显示为复选框，点击可切换；复制出去仍是标准 Markdown 任务列表
- [ ] 状态栏右侧显示「中文 N 字 · 英文 M 词」，与文档实际字数一致
- [ ] 深色模式：默认跟随系统外观；`Cmd+Shift+D` 可手动切换，切换后正文、代码块、表格、目录配色变化，块位置不跳动
- [ ] 关闭有未保存修改的文档时，会弹出保存提示

---

## 4. 资源与路径策略

- 前端只有一份产物：`resources/web/`（`editor.html` / `mermaid.min.js`）加构建期由
  `resources/web/src/`（`editor.css` / `editor.js`）拼出的两个单文件。
  构建时 CMake 把它拷进 macOS bundle 的 `Contents/Resources/web/`，Windows 则拷到 exe 同级的
  `web/`；运行时不依赖仓库路径。
- 内置示例 `resources/samples/welcome.md` 同样随构建拷入；发布包额外在包内保留
  `samples/` 与 `licenses/`，方便用户直接打开示例。
- 图标：macOS 用 `resources/icons/app.icns`（`MACOSX_PACKAGE_LOCATION Resources`），
  Windows 用 `shell/win/app.rc.in` 引用 `resources/win/app.ico`，版本号字段由 CMake 填充。
- 代码字体 JetBrains Mono 以 `.ttf` 形式放在 `resources/fonts/`，构建时拷进产物，
  运行时不依赖系统已安装字体；`OFL.txt` 随发布目录的 `licenses/` 提供。
  回退链为 JetBrains Mono → Menlo → SF Mono → 系统等宽，改动字体时不要破坏这条链。
- 语法高亮与块模型全部在 `resources/web/src/`（构建期按 manifest 拼成 `editor.js`），不依赖第三方解析/高亮库；
  分层与消息协议见 `docs/WEBVIEW-ARCHITECTURE.md`。

---

## 5. 未能完成 / 受限的部分

1. **Windows 包未在本机复现**：本机是 macOS，没有 MSVC，
   无法交叉编译。产物已由 Windows 机器按第 2 节脚本构建并校验，本机未重复构建。
2. **仅 arm64 架构**：macOS 包只包含 arm64 切片，Intel Mac 需要重新构建。
3. **Fenestra 包体积与 PDF 版式未复核**：Fenestra 包体积以 `package_fenestra_macos.sh`
   当次产物为准；Fenestra macOS 的 PDF 走框架 `export_pdf`，未按旧壳 Typora 样张逐页比对。
4. **拖拽打开**：功能已实现（`dragEnterEvent`/`dropEvent`），但当前环境无法用自动化
   模拟真实的 Finder 拖放；其余打开方式（文件对话框、命令行传入路径）已实际验证。
5. **导出 PDF（已解决）**：本批次曾判定不提供——`WKPDFConfiguration`（`createPDFWithConfiguration:`）
   只有 `rect` 与 `allowTransparentBackground`，没有分页 API，整篇会是一张长页；
   `printOperationWithPrintInfo:` 又会在 `runOperation` 里持续写盘不返回。
   最终方案是**逐页 `createPDF` 抓内容，再用超集字体共享手工拼成 A4**
   （`shell/mac/pdf_export.mm`），不经过系统打印面板；版式按 Typora 样张对齐，
   表格铺满正文宽；代码块不超过一页时整块保留。
6. **链接的复制验证方式**：`Cmd+A`/`Cmd+C` 在 WKWebView 外壳里不会产生选区（历史遗留），
   因此链接的「复制出标准 Markdown」走产品自身的 `copy` 处理器 + 合成 `DataTransfer` 读取
   `text/plain` 验证；真实 `Cmd+C` 写入系统剪贴板的最终结果仍需人工确认。

> Apple 公证自 1.0.6 起已接入，1.4–1.14 的 Ad-hoc 记录只作历史，不代表当前发布包。

---

## 6. Windows 原生薄外壳（阶段 B）打包与基线

**这一节是 Windows 的发布路径**：产物 `dist/Mote-Windows/` 与 `dist/Mote-Windows.zip`，
不含 Qt。

### 6.1 打包

在已加载 MSVC 2022 x64 环境的 PowerShell 中：

```powershell
powershell -ExecutionPolicy Bypass -File tools\package\package_windows.ps1
```

- 默认构建目录 `build/windows`（可用 `-BuildDir` 覆盖），`-SkipBuild` 跳过编译。
- 默认产物名 `Mote-Windows`（可用 `-OutName` 覆盖）。
- 产物 `dist/Mote-Windows/`：`Mote.exe`、`WebView2Loader.dll`、`web/`、`fonts/`、
  `samples/`、`licenses/`；同名 zip。
- 自检：产物内不得出现 `Qt6*.dll` 与 `platforms/qwindows.dll`；`dumpbin /dependents`
  只允许系统 DLL（`api-ms-*` 放行）。
- 实测（2026-11-14，MSVC 14.44 / WebView2 Runtime 157.0.4341.46）：

| 项 | 值 |
|---|---|
| Mote.exe | 632,832 字节（静态 CRT） |
| WebView2Loader.dll | 165,968 字节 |
| zip | 607,489 字节 |
| 依赖 | USER32 / ole32 / ADVAPI32 / SHLWAPI / SHELL32 / COMCTL32 / KERNEL32 |
| Qt 文件 | 0 |

绿色包就绪后可按 2.3 打安装包（Inno Setup 6，产物 `dist/Mote-Setup-<版本>.exe`）；
缺 WebView2 Runtime 的干净机可以用安装包里的可选任务代下载安装。

### 6.2 截图与页面基线

`MOTE_EVAL`、`MOTE_SNAPSHOT`、`MOTE_SNAPSHOT_DELAY` 在 Windows 与 mac 同名同义；
Windows 用 `CapturePreview` 直接渲染（不依赖截屏）。基线命令：

```powershell
$env:MOTE_LOG="$env:TEMP\mote-snap.log"; $env:MOTE_KEYLOG="1"
$env:MOTE_EVAL="document.querySelectorAll('.block').length"
$env:MOTE_SNAPSHOT="$env:TEMP\mote-snap.png"
dist\Mote-Windows\Mote.exe dist\Mote-Windows\samples\welcome.md
```

实测：`JSLOG EVAL 44`（44 个 block），`NATIVE stats cjk=909 words=345`，
PNG 1180×800 / 105,464 字节，页面正常渲染。

mac 对照基线需在 mac 上以同一命令产出后比对（当前 Windows 机器无法运行 mac 版），
比对时关注：正文排版、代码块高亮、状态栏样式（类名不同但样式应一致）。

