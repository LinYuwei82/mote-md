# Mote

**C++20 原生薄外壳 + 系统 WebView 的 Markdown 查看 / 编辑器：macOS 用 AppKit + WKWebView（发布包不含 Qt），Windows 用 Win32 + WebView2；正文的渲染与编辑交给系统 WebView，前端零框架、无打包器（构建期按清单把 `resources/web/src/` 拼成单文件），不引入 Electron 一类运行时。两端共用 `core/` 与同一份前端资源。**

## 功能

按当前实际已实现的能力（macOS 与 Windows 的 Fenestra 壳均已实机验收并进入默认发布链：Windows 于 2026-12-04 按 joint-flip 联动翻转默认发布链（代码 `79ec891`、实机验收矩阵 A–F 全绿，docs/实机验收-Windows-Fenestra-2026-12-04.md），首个正式版为 1.0.41 / build 38（tag `mote-v1.0.41+38`，仅 Windows）；macOS 发布链已先切到 Fenestra（`publish_macos.sh` 默认 `MAC_UPDATE_MODE=fenestra`），线上 macOS 暂维持旧壳 1.0.40 产物、随后跟进；旧壳链路两端保留为回退/回滚通道（macOS 另有 Sparkle 历史回滚）；Windows 上快捷键把 `Cmd` 换成 `Ctrl`）：

- **所见即所得块编辑**：正文按空行切块，点击某块即就地显示该块的 Markdown 原文，其余块保持排版效果；离开该块后按原文重新渲染。
- **上下方向键跨块**：光标在块首/块尾时，`↑`/`↓` 移到相邻块，并按原光标的横向位置落到目标块的首行/末行；块内逐行移动、表格 `Tab` 与 `Shift+方向键` 保持原生行为。
- **代码块**：围栏代码块带语法高亮（内置轻量高亮，无第三方解析/高亮库）、左侧行号与语言徽标；点击徽标可改语言。
- **表格与分隔线**：表格就地编辑（单元格、分隔行、对齐），分隔线可直接选中修改。
- **目录（TOC）**：由标题生成，点击跳转；`Cmd+Shift+L` 开关。
- **查找替换（`Cmd+F`）**：整篇按可见文本检索，命中可跨块；在查找框用 `⌥↩`（或粘贴多行）输入换行即可跨段匹配。块内命中可以跨行内标记：只要起点/终点不在格式内部，替换会连同完整的内联结构一起换掉；起点/终点落在 `**`、链接或行内代码内部时会拒绝，避免留下不成对的标记。表格里的 `|`、代码里的 ``` 等替换仍拒绝；跨块替换遇到代码块、表格或分隔线边界也会拒绝，并在查找条上说明原因。
- **缩放**：`Cmd+=` / `Cmd+-` / `Cmd+0`。
- **源码模式**：`Cmd+E` 在渲染态与纯文本 Markdown 之间切换。
- **图片**：粘贴或拖入图片会落盘到 Markdown 同目录的 `assets/`，并插入相对路径；相对路径图片按文档所在目录解析。
- **新建**：`Cmd+N`；当前文档有未保存修改时先询问「保存 / 不保存 / 取消」。
- **快捷键与斜杠命令**：见下。
- **块类型转换**：右键任意块弹出「转为」，支持正文、标题 1–3、无序/有序列表、引用、代码块；多选可合并成一个列表。
- **任务列表**：`- [ ]` / `- [x]`（`*`、`+` 作列表符号、缩进子项同样支持）渲染成可点击复选框；点击即改写原文的 `[ ]`／`[x]`，一次撤销可还原。复选框不进入框选复制的文本，复制出去仍是标准 Markdown 任务列表；编辑态下任务标记是可见文本，可直接用键盘改。
- **字数统计**：状态栏右侧显示「中文 N 字 · 英文 M 词」。中文按 CJK 字符逐个计数（含扩展 A 区与兼容区），英文按「连续字母/数字算一个词、词内可含 `'`／`-`／`’`」计数；代码块正文计入、围栏与行号不计。
- **深色模式**：默认跟随系统外观（macOS 读 `NSApp.effectiveAppearance`，Windows 读注册表 `AppsUseLightTheme` 并响应 `WM_SETTINGCHANGE`），也可用「视图 → 深色模式」(`Cmd+Shift+D`) 手动切换；手动切换后可用「跟随系统外观」交回系统。切换只换配色，不改文档内容、块几何与编辑状态。
- **链接**：渲染态下 `[文字](地址)` 的文字显示为蓝色带下划线的链接（地址本身仍是零宽标记，不占位、不进入框选复制）；普通点击仍进入编辑态，`Cmd+Click` 才跳转——外部链接交给系统默认浏览器，相对路径的 `.md` 在应用内打开（走未保存确认），文件不存在时弹提示不崩。编辑态显示原始 `[文字](地址)`，复制出去是标准 Markdown。
- **导出 HTML**：`Option+Cmd+E`（「文件 → 导出 HTML…」）导出单文件自包含 HTML——样式内联、图片转 base64 内嵌、代码高亮与任务复选框状态保留，导出过程不改动原文档与 `dataset.raw`。
- **导出 PDF**：`Cmd+P`（「文件 → 导出 PDF…」）导出 A4 多页、无页眉页脚；源码模式下禁用。旧壳 macOS 按 Typora GitHub 主题的版式对齐（正文 10.33pt、页边距 37.6/45.4pt、表格铺满正文宽、代码块不超过一页时整块保留），已用样张逐页比对；Windows 端走 Chromium `PrintToPdf`，分页由引擎决定，未做逐页像素比对。Fenestra macOS 已改为与旧壳共用 `pdf_export.mm`：导出前进入 `body.pdf-export`、按安全切点分页并拼成 A4，不再走框架整页 `export_pdf`。已用同一份欢迎文档复验，5 页 A4 与旧壳逐页渲染像素一致，页边距、字体、表格与图片分页均对齐（见 [PDF 版式对比](docs/PDF版式对比-Fenestra-vs-旧壳-1.0.40.md)）。
- **在线更新**：启动 10 秒后检查一次，之后每 24 小时一次；macOS 在「Mote → 检查更新…」、Windows 在「文件 → 检查更新…」可随时手动触发。两端共用 `modules/update` 的检测层与 `UpdateEngine`：客户端先用内嵌公钥验证 `manifest.json` 的 Ed25519 签名，再解析清单、比较版本/构建号、按 install_id 灰度与强制策略给出判定（已是最新 / 有新版本 / 当前系统过低 / 本轮灰度未命中），提示文案统一为中文。「发现新版本」弹窗显示版本号、发布时间、包大小，清单带可选 `notes_url` 时追加一行可点击的「查看完整更新说明…」。两端读同一份带签名的 `manifest.json`：macOS 取 `platforms.macos`——Fenestra 壳在应用内下载 `artifacts.zip`，按清单校验 SHA256/大小后交换 `.app` 并重启（替换前检查未保存文档）；旧 Sparkle 壳取 `artifacts.dmg`，交给 Sparkle 下载并验证 appcast EdDSA 签名后替换重启。若处于 Gatekeeper App Translocation（隔离路径）只读路径，先提示把 Mote 移到「应用程序」再更新。Windows 取 `platforms.windows`，确认后应用内下载更新包，弹窗内显示百分比与「已下载 / 总大小」并可取消，失败自动重试最多 3 次（间隔 2 秒；4xx 与非法地址不重试），下载完用 SHA256 校验——安装版取 `artifacts.setup`（静默安装后自动重启），绿色版取 `artifacts.portable`（校验通过后打开所在文件夹，解压覆盖）。
- **页面内状态栏**：原生外壳把状态栏画在前端页面底部（`body.platform-mac` / `body.platform-win`），显示打开/保存/导出提示与字数统计。
- **多窗口与最近打开**：一窗一文档；`Cmd/Ctrl+Shift+N` 新建窗口，外部再次打开文件走新窗口、同路径已打开则聚焦原窗口。每窗口独立撤销栈，关非最后窗口不影响其他窗口。「文件 → 最近打开」列最近 10 条（mac `UserDefaults` / win `HKCU\Software\Mote`），失效路径置灰、可清除。关窗遇未保存修改询问「保存 / 不保存 / 取消」；Fenestra macOS 的应用退出确认由框架 `quit_guard` 提供，只给「退出 / 取消」，需要保存请先在窗口内保存或关窗。
- **Windows 文件关联**（1.0.40）：安装器只登记 ProgID `Mote.md` 与 `.md` 的「打开方式」列表，不静默改写系统默认程序；首次启动（或 `.md` 仍未指向 Mote）时提示一次并打开系统「默认应用」，由用户手动选择。
- **关于 Mote**：macOS 在「Mote → 关于 Mote」、Windows 在「文件 → 关于 Mote…」。旧壳双平台用同版式自定义对话框（图标、版本号、版权、官网链接、检查更新入口）；Fenestra macOS 改用框架关于页（同样展示版本/构建/更新状态/官网链接，并保留「检查更新…」），Fenestra Windows 复用旧壳的 `about_dialog`。
- **目录手型光标**：鼠标移到目录栏（条目文字行、行间空隙、栏内空白）都是系统手型指针，避免移动时手型闪烁；折叠按钮与滚动条保留自身光标语义。

## 构建与运行（macOS）

依赖：

- macOS 14 及以上（Apple Silicon，arm64）；CMake 目标为 `-mmacosx-version-min=14.0`
- Xcode Command Line Tools
- CMake 3.25+

构建：

```bash
cmake -S native --preset macos-release
cmake --build build/release
ctest --test-dir build/release                   # core + win_encoding 单测，无需 GUI

open build/release/Mote.app                      # 或直接运行
./build/release/Mote.app/Contents/MacOS/Mote 文档.md
```

当前 Fenestra 壳构建（需本机 Fenestra 仓库）：

```bash
cmake -S native -B build/fenestra -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DMOTE_FENESTRA_SHELL=ON \
  -DMOTE_FENESTRA_ROOT=/path/to/fenestra
cmake --build build/fenestra --target MoteFenestra
open build/fenestra/MoteFenestra.app
```

Fenestra 构建的 `ctest` 为 3 项（另有 `update_fenestra_tests`；仅 `MOTE_FENESTRA_SHELL=ON` 时加入）。

Fenestra 发布打包（Developer ID 签名 + 公证 + DMG + 自动更新 zip）：

```bash
MOTE_FENESTRA_ROOT=/path/to/fenestra bash tools/package/package_fenestra_macos.sh
# 产物：dist/Mote-Fenestra-macOS-native-<版本>.dmg
#       dist/Mote-Fenestra-macOS-native-<版本>.zip（顶层仅 MoteFenestra.app）
```

发布门禁会拒绝 Fenestra 包中的 Sparkle.framework、`SUFeedURL` 和
`SUPublicEDKey`，并校验主程序内嵌的 v2 manifest 地址。manifest 同时记录
DMG 与 zip 的真实大小和 SHA256；Fenestra 客户端下载 zip、复验清单与摘要、
交换 `.app` 后重启。

旧 `Mote.app` / `package_macos.sh` 仅作为 Sparkle 历史回滚 target 保留，
不属于当前 Fenestra 发布链；其 `-DMOTE_RELEASE_BUILD=ON` 仍要求
`resources/Sparkle.framework`。`publish_macos.sh` 默认 `MAC_UPDATE_MODE=fenestra`，
只有显式设置 `MAC_UPDATE_MODE=sparkle` 才生成/上传 appcast。

**从已安装 Sparkle 旧版迁移：**已安装旧版本的用户需要手动下载安装，不会自动升级。
旧客户端的自动更新依赖 appcast 和旧包渠道，不能保证识别新的 Fenestra zip/签名信封。
请从官网下载新 DMG，退出旧 Mote 后拖入“应用程序”完成一次性手动覆盖；首次启动
Fenestra 版之后，才使用上述原生 zip 更新。不要宣称旧版可无感迁移。

`tools/preflight.sh` 可在干净构建后跑一次启动冒烟。

### Windows 原生外壳（默认发布链：Fenestra 壳）

需要 VS2022（C++ 桌面开发）、CMake ≥ 3.25、WebView2 SDK（`WEBVIEW2_SDK`）与 Evergreen Runtime。从零装机的完整步骤（Build Tools 组件 ID、静默安装、各项验证命令）见 [docs/windows-native-build-setup.md](docs/windows-native-build-setup.md)。

仓库另有 `MoteFenestraWin` 目标（`-DMOTE_FENESTRA_SHELL=ON`），2026-12-04 起 **Windows 默认发布链即 Fenestra 壳**（joint-flip，代码 `79ec891`，首版 1.0.41+38）：`release-windows.yml` 默认检出 Fenestra（pin 读 `tools/release/FENESTRA_REF.txt`）并构建 `MoteFenestraWin.exe`，`WIN_UPDATE_MODE` / `-WinUpdate` 默认 `fenestra`；`package_windows.ps1` 未显式传参时按 `CMakeCache` 壳形态自动取源 exe 与 zip 尺寸上限（fenestra 2.5 MB），publish 脚本断言发布形态与构建缓存一致、错配即红；guard 的 `--win-update fenestra` 门禁绿色包内 `WebView2Loader.dll` 与壳 EXE 同层随包（guard 1.3.0 起）。旧 `Mote.exe` 仅作回退通道（显式 `-WinUpdate legacy` / dispatch 选 `legacy`）。CI 的 `windows-fenestra` job 持续把 Fenestra 构建纳入回归网（跨仓检出、构建 + 三项单测 + 产物冒烟 + `MOTE_BUILD` stamp 断言，见 `ci.yml`）；Windows 实机验收矩阵 A–F 已于 2026-12-04 全绿（docs/实机验收-Windows-Fenestra-2026-12-04.md）。

```bat
set WEBVIEW2_SDK=C:\dev\webview2sdk\pkg
:: 在 "x64 Native Tools Command Prompt for VS 2022" 里执行，保证 cl.exe 在 PATH
cmake -S native --preset windows-release
cmake --build build/windows
ctest --test-dir build/windows                     :: core + win_encoding 单测，无需 -C
```

Ninja 是单配置生成器：产物直接在 `build/windows\`，没有 Debug/Release 子目录，`ctest` 也不需要 `-C`。若坚持用 Visual Studio 生成器，工程已收敛为单一配置——`cmake -S native -B build/windows-vs -A x64` 只会生成 Release（Debug 等多余配置不出现），命令需带 `--config Release` / `ctest -C Release`；要换配置用 `-DMOTE_BUILD_CONFIG=Debug`。

打包（产物 `dist/Mote-Windows/` 与 `dist/Mote-Windows.zip`，不含 Qt）：

```powershell
powershell -ExecutionPolicy Bypass -File tools\package\package_windows.ps1
# 可选安装包（Inno Setup 6）：产物 dist\Mote-Setup-<版本>.exe
powershell -ExecutionPolicy Bypass -File packaging\build_installer.ps1
```

验收与实测记录见 [docs/REBUILD-GUIDE.md](docs/REBUILD-GUIDE.md)、[docs/REBUILD-PITFALLS.md](docs/REBUILD-PITFALLS.md) 与 [docs/发布工作流.md](docs/发布工作流.md)；
打包细节见 [packaging/PACKAGING.md](packaging/PACKAGING.md) 第 6 节，历史验收记录见 [packaging/HISTORICAL-ACCEPTANCE.md](packaging/HISTORICAL-ACCEPTANCE.md)。

快捷键说明：`Ctrl+Shift+S`（另存为）与 `Ctrl+Alt+E`（导出 HTML）会被 WebView2/Chromium 在浏览器层先消费，外壳用进程内低级键盘钩子提前截获，键位与 mac 侧保持一致（`Cmd` 对应 `Ctrl`）；其余 `Ctrl+S/O/P/…`、`Ctrl+Shift+L/D`、`Ctrl+/` 走 `AcceleratorKeyPressed` 分发。

### 发布与在线更新

产物托管在 `https://dl.xiaotu.online`（阿里云 OSS，CNAME 直连，无 CDN 层），key 固定：

| 用途 | OSS key |
| --- | --- |
| macOS DMG（手动下载/迁移） | `mote/mote-<version>-macos-arm64.dmg` |
| macOS app zip（Fenestra 自动交换） | `mote/mote-<version>-macos-arm64.zip` |
| 旧壳 Sparkle feed（仅 legacy 回滚） | `mote/updates/<channel>/appcast.xml` |
| 统一更新清单（两平台同一份，Ed25519 验签） | `mote/updates/<channel>/manifest.json` |
| 发布说明页（清单 `notes_url` 指向它） | `mote/release-notes-<version>.html` |
| Windows 绿色包（zip） | `mote/mote-<version>-win64-portable.zip` |
| Windows 安装包（exe，可选） | `mote/mote-<version>-win64-setup.exe` |

```bash
MOTE_FENESTRA_ROOT=/path/to/fenestra bash tools/package/package_fenestra_macos.sh  # 签名 + 公证 + DMG + zip
MOTE_BUILD=$(tr -d '[:space:]' < BUILD.txt) bash tools/release/publish_macos.sh      # 公证/结构门禁 → manifest.json → 上传 DMG+zip+清单 → 线上校验
```

发布脚本会自动检测 `docs/release-notes-<版本>.html`：存在就上传到
`mote/release-notes-<版本>.html` 并写进清单 `notes_url`。要指向外部页面时再用
`NOTES_URL=https://... bash tools/release/publish_macos.sh` 覆盖（必须是绝对地址，
脚本不再自动上传）。

```powershell
powershell -ExecutionPolicy Bypass -File tools\package\package_windows.ps1
powershell -ExecutionPolicy Bypass -File tools\release\publish_windows.ps1   # 校验 → SHA256 → manifest.json → 上传 zip/安装包/清单 → 线上校验
```

在 macOS 上发布 Windows 包时用等价的 bash 脚本（读同一份 `~/.config/xiaotu-updates/.env`）：

```bash
BUILD=$(tr -d '[:space:]' < BUILD.txt) \
  bash tools/release/publish_windows.sh              # 定位产物 → 清单 → 上传 → 线上校验
```

**发布号与构建号（2026-12 起）**：正式发布只从 annotated tag `<project>-v<semver>+<build>` 触发（Mote 即 `mote-v1.0.40+37`），版本读仓库根 `VERSION.txt`、构建号读仓库根 `BUILD.txt`，tag 里的 semver/build 必须与二者一致且 build 大于已发布最大值。本地创建并推送 tag：

```bash
python3 tools/release/release_tag.py create --dry-run   # 先看版本/构建来源
python3 tools/release/release_tag.py create --push      # 按 VERSION.txt / BUILD.txt 创建并推送
```

CI 用 `release_tag.py parse --ensure-latest` 解析 tag 并注入 `MOTE_BUILD`；GitHub Actions
手动触发「Windows 发布」时同样以 tag 为准。手动打包/发布未显式传构建号时，脚本读本项目根
`BUILD.txt`（不再从 git 计数或其他项目推算），保证清单、二进制与 tag 一致。

- 产物定位：绿色包默认取 `dist/Mote-<版本>-win64-portable.zip`，不存在时回落 `dist/Mote*.zip`（含打包脚本默认的 `dist/Mote-Windows.zip`）；安装包自动找 `dist/Mote-Setup-*.exe`（也可用 `ZIP_PATH` / `SETUP_PATH` 显式指定）。
- 正式发布的构建号以 tag `mote-v<semver>+<build>` 为准（build 来自 `BUILD.txt`，与 Windows 构建时的 `-DMOTE_BUILD` 相同）：清单 `build` 比安装包新会让客户端反复提示同一版本。
- 官网与下载页统一由独立仓库 **site**（默认与 mote 同级）维护：mote 里的 `deploy_site.sh` 读取 `../site` 发布 ECS 正式站；独立 OSS 桶 `xiaotu-site-sz` 用 `publish_site_oss.sh` 发布 `pre.xiaotu.online` 预览镜像（可用 `SITE_DIR=/path/to/site` 指定检出位置）。旧的单页站点与 `publish_site.ps1` 已退役，`dl.xiaotu.online` 根路径只做跳转，不再承载页面。
- 版本号只改仓库根的 `VERSION.txt`（单行 `x.y.z`），下一次发布的构建号只改 `BUILD.txt`（单行数字），各发布脚本、`release_tag.py` 与 CMake 都从那里读。
- 发布说明页：把 `docs/release-notes-<版本>.html` 放进仓库即可，macOS 与 Windows 发布脚本都会自动上传并写进清单 `notes_url`，客户端弹窗据此显示「查看完整更新说明…」。要指向外部页面时用 `NOTES_URL`（绝对地址）覆盖，此时脚本不再上传本地文件；缺页则不写该字段，老清单与老客户端都不受影响。已发布版本可用 `tools/release/manifest_v2.py resign --notes-url <地址>` 补发，无需重新打包。
- 当前 Fenestra macOS 链路只使用 manifest Ed25519 签名与 zip SHA256，不登记 Appcast 公钥；清单私钥在发布机 `~/.config/mote-updates/ed25519_seed.b64`。旧壳的 Sparkle EdDSA 密钥仅用于 `MAC_UPDATE_MODE=sparkle` 历史回滚。
- 检查与更新时机由自研 `UpdateEngine` 控制：Fenestra 负责 HTTP 下载、SHA256/大小校验、`.app` 交换和重启；替换前会检查未保存文档。
- Windows 按安装形态取包：exe 同级有 `unins000.exe` 判为安装版，优先用 `platforms.windows.artifacts.setup`；否则用 `artifacts.portable` 的 zip；清单缺首选产物时回落到另一种。下载在应用内完成并校验 SHA256：安装版静默安装后自动重启，绿色版下载校验后提示、自动退出并打开所在文件夹，由用户解压覆盖。两条路径都会先检查未保存文档。
- `publish_windows.ps1` 会一并发布安装包（`dist\Mote-Setup-<版本>.exe` 存在时），并逐项校验线上 zip、安装包与清单三者一致。
- 两个平台共用一份 `manifest.json`：Fenestra macOS 取 `platforms.macos.artifacts.zip`（顶层仅 `.app`），旧 macOS 壳取 `artifacts.dmg`；Windows 取 `artifacts.setup` / `artifacts.portable`，不会把 `.dmg` 或 macOS zip 当成 Windows 包。

### 官网（xiaotu.online）

官网是独立仓库 **site** 下的多页静态站（首页、三款产品页、下载页、文档页、隐私页、404、sitemap 与 robots），默认检出在 mote 同级目录。备案（粤ICP备2026190345）已通过，正式站托管在 ECS 的 nginx 上；独立 OSS 桶 `xiaotu-site-sz` 作为 `pre.xiaotu.online` 的预览镜像。mote 里的发布脚本通过 `SITE_DIR`（默认 `../site`）定位站点源码：

```bash
bash tools/release/deploy_site.sh                    # rsync ../site → ECS:/var/www/xiaotu
bash tools/release/publish_site_oss.sh               # 同步 ../site → OSS 桶 xiaotu-site-sz（pre 预览镜像）
bash packaging/renew_site_cert.sh                # 续期 pre 域名证书并更新到 OSS
SKIP_LINK_CHECK=1 bash tools/release/deploy_site.sh  # 跳过死链门禁（不推荐）
DEPLOY_HOST=user@host bash tools/release/deploy_site.sh
SITE_DIR=/path/to/site bash tools/release/deploy_site.sh  # 站点仓库不在默认位置时
```

- 发布前做本地完整性检查（入口页、下载页、样式、脚本、图标）与死链门禁：页面里指向 `dl.xiaotu.online` 的下载链接必须全部 200，否则直接失败。
- 页面里的版本号、体积、SHA256 与下载地址由 `python3 tools/render_download.py` 从三份 `manifest.json` 渲染（默认扫描 `../site`，可用 `MOTE_SITE_DIR` 覆盖）；发布前用 `--check` 比对，避免手抄值过期（站点脚本运行时也会做同样的校准，静态值只是兜底）。
- 同步用 `rsync -az --delete`，远端站点目录与 site 完全一致；发布后校验入口页、下载页与静态资源都在。
- 服务器侧只需一次配置：deploy 用户公钥、`/var/www/xiaotu` 属主、nginx 站点（[packaging/nginx-xiaotu.conf](packaging/nginx-xiaotu.conf)）。
- 两个域名分工：`xiaotu.online` 放官网页面（site），`dl.xiaotu.online` 放安装包、手册与更新清单（OSS），页面里的下载链接直接指向后者。
- OSS 镜像依赖桶级 `SupportSubDir=true`，否则 `/xiaotu/`、`/download/` 会回落到首页；`publish_site_oss.sh` 会自动写入该配置。
- `pre` 的证书由 `renew_site_cert.sh` 走 HTTP-01 续期（挑战文件写入 OSS 桶），本机由 `~/Library/LaunchAgents/online.xiaotu.site-cert.plist` 每月 1 日 04:17 触发。

## 快捷键

macOS 用 `Cmd`；Windows 把 `Cmd` 换成 `Ctrl`（`Option` 换成 `Alt`）。

| 分组 | 快捷键 | 作用 |
| --- | --- | --- |
| 文件 | `Cmd+N` / `Cmd+O` / `Cmd+S` / `Cmd+Shift+S` | 新建 / 打开 / 保存 / 另存为 |
| 文件 | `Option+Cmd+E` | 导出 HTML（自包含单文件） |
| 文件 | `Cmd+P` | 导出 PDF（A4 多页；源码模式下禁用） |
| 编辑 | `Cmd+Z` / `Cmd+Shift+Z` | 撤销 / 重做 |
| 编辑 | `Cmd+C` / `Cmd+X` / `Cmd+V` | 复制 / 剪切 / 粘贴 |
| 编辑 | `Cmd+F` | 查找替换条 |
| 格式 | `Cmd+B` / `Cmd+I` / `Cmd+K` / `Cmd+Shift+K` | 粗体 / 斜体 / 链接 / 行内代码（再按一次取消） |
| 格式 | `Cmd+1` / `Cmd+2` / `Cmd+3` | 标题 1/2/3（同级别再按回正文） |
| 格式 | `Cmd+Shift+8` / `Cmd+Shift+7` | 无序 / 有序列表 |
| 格式 | `Cmd+Shift+B` / `Cmd+Shift+C` / `Cmd+Shift+T` | 引用 / 代码块 / 表格 |
| 视图 | `Cmd+Shift+L` | 目录开关 |
| 视图 | `Cmd+E` | 源码模式 |
| 视图 | `Cmd+Shift+D` | 深色模式开关（手动切换会退出「跟随系统外观」） |
| 视图 | `Cmd+=` / `Cmd+-` / `Cmd+0` | 放大 / 缩小 / 实际大小 |

斜杠命令：行首输入 `/` 弹出命令面板，输入过滤，`↑`/`↓` 选择，`Enter` 插入，`Esc` 取消。
右键「转为」：正文、标题 1–3、无序/有序列表、引用、代码块。

## 已知限制

- **仅 arm64**：macOS 包只含 arm64 切片，Intel Mac 需自行重新构建。
- **发布包需 Developer ID + 公证**：`package_macos.sh` 与 `package_fenestra_macos.sh` 都把签名证书与 notarytool 凭据作为硬性前提，不满足直接失败；已删除 `--skip-sign` / `--skip-notarize` 旁路参数。
- **当前 macOS 更新信任链**：manifest 由内嵌 Ed25519 公钥验签，zip 另按清单 SHA256/大小校验；Developer ID 与公证仍是发布门禁。旧壳 Sparkle EdDSA 仅用于历史回滚。
- **macOS 包只依赖系统框架与 Fenestra 静态链接**：Fenestra 包不得携带 Sparkle.framework；WebKit 由系统提供。体积以当次同架构、同压缩方式实测为准，不沿用早期估计。
- **源码模式无语法高亮**：`Cmd+E` 下是纯文本编辑区。
- **跨块查找需要显式换行**：块与块之间在检索文本里按一个换行计算，查询需用 `⌥↩` 或粘贴多行输入换行；命中边界落在行内格式内部时替换会拒绝（查找与高亮仍正常）。
- **深色模式只覆盖正文区域**：网页侧（正文、标题、引用、表格、行内代码、代码块与语法高亮、目录、查找高亮、斜杠浮层）全部跟随主题；状态栏在深色下单独上色。菜单栏仍是系统原生外观，不随文档主题变化。
- **链接跳转**：`Cmd+Click` 外部链接（http/https/mailto）与相对路径的 `.md`；**锚点链接**（`#标题`）按 GitHub 风格的 slug 在文档内跳转（中文保留、去标点、空格转 `-`，重名标题依次加 `-1`、`-2`），未命中时状态栏提示「未找到对应标题」；**图片**按 `img` 渲染，没有 `<a>` 包裹，`Cmd+Click` 不触发任何跳转（相对路径图片仍按文档目录正常显示与导出内嵌）。
- **导出 HTML 是「网页快照」**：单文件、无外部依赖、无脚本；导出后不提供任何交互（链接仍可点，但任务复选框是静态图形）。
- **导出能力两端已实现**：macOS 与 Windows 的 PDF、HTML 导出均已实现并验收；旧壳 macOS 的 PDF 按 Typora 样张对齐版式与分页（表格铺满正文宽、代码块不跨页），Windows 的分页切点由 Chromium 决定；Fenestra macOS 已改为与旧壳共用 `pdf_export.mm`，复验后与旧壳的 A4 分页、页边距和字体一致，见 [PDF 版式对比](docs/PDF版式对比-Fenestra-vs-旧壳-1.0.40.md)。
- **更新链路的已知边界**：`0.3.5` 启动即崩，只能手动重新下载新版本；当前线上 Windows 为 1.0.41（`build` = 38，tag `mote-v1.0.41+38`，Fenestra 壳），macOS 暂维持 1.0.40（`build` = 37）；同一 semver 的双平台构建号默认必须相同，单平台热修须走发布入口的显式声明（sh 侧 `HOTFIX_REASON="…"`、ps1 侧 `-HotfixReason "…"`）放行并留痕，见 [设计-单平台热修入口显式化](docs/设计-单平台热修入口显式化.md)；`0.3.10` 与 `1.0.3`–`1.0.32` 的 OSS 包已清理（1.0.32 全套归档在 GitHub Release `v1.0.32+29`），升级路径不再逐一冒烟；**1.0.4 的 macOS 包曾因缺 Sparkle.framework（DMG 750 KB）导致应用内更新退回浏览器下载**，该残缺包已从 OSS 删除，且旧壳 `MOTE_RELEASE_BUILD=ON` + `package_macos.sh` 多层门禁硬拦截缺 framework 的产物；Fenestra 链走另一套门禁（拒绝 Sparkle，要求 zip/dmg 与 manifest 摘要一致）；干净状态与带 quarantine 的首次安装已在 macOS 手工验证，但尚无自动化覆盖，断网/下载中断仍未验证（Windows 现在会对可重试错误自动重试 3 次）；Windows 安装版静默安装并自动重启，绿色版下载校验后提示、自动退出并打开所在目录，由用户解压覆盖。
- **OSS 已迁至深圳**：2026-11-26 备案通过后从香港迁到华南1（深圳）桶 `xiaotu-update-sz`，`dl.xiaotu.online` 域名与对象键不变，已安装客户端无需改动；旧香港桶已清空删除。
- **任务复选框的复制**：复制处理器剔除隐藏标记；脚本用 `DataTransfer` 走产品同一条 `copy` 处理逻辑验证，真实 `Cmd+C` 写入系统剪贴板的最终结果仍需人工确认。
- 目录在源码模式下隐藏；正在编辑的块在重排前标题高亮可能滞后一帧。

## 目录结构

```
native/CMakeLists.txt    原生构建入口：读仓库根 VERSION.txt 的版本号，按平台生成 target
native/tests/            无窗口单测（core_tests、win_encoding_tests；Fenestra 构建另含 update_fenestra_tests）
core/                    无平台 API 的共享核心
  json / base64 / paths  协议解析、图片解码、路径与 file:// 目录
  js_bridge              外壳 → 页面的脚本片段
  editor_controller      页面代次、ready 缓存、消息分发、脏标记
  image_store            assets/ 落盘与重名处理
  command_table          菜单唯一来源
  inject_chunks          大文档分片切分（UTF-8 安全）
modules/update/          更新清单解析、版本比较与升级判定（两端共用，不碰网络）
modules/update-fenestra/ Fenestra macOS 更新桥接：下载、验签、zip 校验、.app 交换（旧壳不链接）
modules/win_encoding/    UTF-8 ↔ wide / 路径 / 控制台代码页（POSIX 有等价实现，实际 Windows 使用）
shell/mac/               旧壳（线上 1.0.40）：AppKit + WKWebView，窗口、菜单、对话框、PDF/HTML、拖放、Sparkle 更新检查
shell/win/               旧壳（Windows 回退通道，历史线上 1.0.40）：Win32 + WebView2，窗口、菜单、对话框、拖放、PDF/HTML、应用内更新
shell/fenestra_mac/      Fenestra 壳（当前 macOS 发布链）：框架窗口/菜单/关于页 + zip 原生更新
shell/fenestra_win/      Fenestra 壳（当前 Windows 默认发布链，首版 1.0.41+38）：框架窗口/菜单/关于对话框
resources/
  web/                   前端资源（editor.html / mermaid.min.js；editor.js / editor.css 为构建产物）
  web/src/               前端 JS 源码分片（唯一源码；构建期按 editor.manifest.json 拼成 editor.js）
  web/src/css/           前端 CSS 源码分片（唯一源码；构建期按 css.manifest.json 拼成 editor.css）
  fonts/                 JetBrains Mono（Light）与 OFL.txt
  icons/                 应用图标
  samples/               内置示例文档与示例图
  win/                   Windows 资源脚本（图标）
  Sparkle.framework      仅旧 macOS 壳回滚使用（已 gitignore；Fenestra 不链接/拷贝）
packaging/               Inno Setup 配置、公证 entitlements、nginx 与证书续期脚本
tools/release/           发布脚本：清单生成与签名、双平台发布、官网同步、guard 校验
tools/editor/            前端分片拼接（split_editor.py）与纯函数/事件级测试
tools/package/           双平台打包脚本（macOS 签名/公证/DMG、Windows 绿色包；含 Fenestra macOS）
tools/dev/               Fenestra 开发态 Vite/IPC 适配
icon-design/             应用图标设计稿与导出脚本（fonts/ 与 __pycache__/ 不入库）
docs/                    架构、设计与验收文档
screenshots/             文档引用的截图
VERSION.txt              版本号唯一来源（单行 x.y.z）
package.json / vite.config.mjs  Fenestra 开发态前端构建与 dev server 配置（发布产物仍由 CMake 拼装）
```

> 官网静态站已拆到独立仓库 **site**（默认与 mote 同级）；mote 的 `tools/release/deploy_site.sh`、`publish_site_oss.sh` 与 `tools/render_download.py` 通过 `SITE_DIR` / `MOTE_SITE_DIR`（默认 `../site`）读取它。

## 文档

- [docs/技术方案.md](docs/技术方案.md)：当前实际架构、在线更新方案、方案 A/B 取舍与实施状态
- [docs/DECISIONS.md](docs/DECISIONS.md)：接手先读的决策记录、硬约束与 Fenestra 迁移快照
- [docs/Mote-重构前体检-结论.md](docs/Mote-重构前体检-结论.md)：重构前代码体检（基线 `9bc20b6`，已落后，重复代码行数与估时需重跑）
- [docs/Mote-用户手册.md](docs/Mote-用户手册.md)：面向使用者的完整手册（20 章，`packaging/tools/make_user_manual.py` 生成 PDF）
- [docs/发布工作流.md](docs/发布工作流.md)：从打包到 OSS 上线、补发说明页、凭据位置与验收命令
- [docs/OSS-发布布局.md](docs/OSS-发布布局.md)：三个产品在 OSS 上的对象布局、缓存策略与体积
- [docs/更新清单Schema-v2.md](docs/更新清单Schema-v2.md)：manifest.json 字段、验签规则与 `resign` 用法
- [docs/release-notes-1.0.41.html](docs/release-notes-1.0.41.html) / [.md](docs/release-notes-1.0.41.md)：当前版本发布说明（Windows 默认发布链首版 Fenestra 壳、应用内自动升级与签名信封校验上线；macOS 暂维持 1.0.40）
- [docs/release-notes-1.0.40.html](docs/release-notes-1.0.40.html) / [.md](docs/release-notes-1.0.40.md)：上一版本发布说明（Windows `.md` 关联注册与首次启动引导，macOS 同步同版本）
- [docs/release-notes-1.0.39.html](docs/release-notes-1.0.39.html) / [.md](docs/release-notes-1.0.39.md)：Finder 双击 `.md` 多开空白窗口修复
- [docs/release-notes-1.0.38.html](docs/release-notes-1.0.38.html) / [.md](docs/release-notes-1.0.38.md)：macOS 保存对话框粘贴文件名修复；[1.0.37](docs/release-notes-1.0.37.md) 为 Windows 启动性能优化
- [docs/release-notes-1.0.36.html](docs/release-notes-1.0.36.html) / [.md](docs/release-notes-1.0.36.md) 及更早版本：历史发布说明，见 `docs/release-notes-*`
- [docs/release-notes-1.0.4.html](docs/release-notes-1.0.4.html)：1.0.4 发布说明（Windows 编码识别、构建号修正）
- [docs/release-notes-1.0.3.html](docs/release-notes-1.0.3.html) / [1.0.2](docs/release-notes-1.0.2.html) / [1.0.1](docs/release-notes-1.0.1.html) / [1.0.0](docs/release-notes-1.0.0.html)：1.0 各版发布说明
- [docs/release-notes-0.3.9.md](docs/release-notes-0.3.9.md) / [docs/release-notes-0.3.10.md](docs/release-notes-0.3.10.md)：0.3.x 近期版本发行说明（Windows 应用内更新、新图标）
- [docs/REBUILD-GUIDE.md](docs/REBUILD-GUIDE.md)：复刻技术手册（历史归档；顶部有当前做法摘要）；[坑清单 P01–P43](docs/REBUILD-PITFALLS.md) 与 [打包坑点详解](docs/REBUILD-PACKAGING-PITFALLS.md) 单独成篇
- [docs/Windows-启动性能测量与优化方案.md](docs/Windows-启动性能测量与优化方案.md)：Windows 启动链路测量与优化方案（1.0.36 实测，1.0.37 已落地部分项）
- [docs/回滚Runbook.md](docs/回滚Runbook.md)：清单 / appcast / 整版本回退的紧急操作
- [packaging/PACKAGING.md](packaging/PACKAGING.md)：打包、产物与验收记录（当前命令以本节与脚本为准）；[Qt 时代历史验收记录](packaging/HISTORICAL-ACCEPTANCE.md)
- [docs/WEBVIEW-ARCHITECTURE.md](docs/WEBVIEW-ARCHITECTURE.md)：历史归档（Qt 时代路径已过时；块模型、消息协议与按键链路仍有效）
- [docs/COLLAB.md](docs/COLLAB.md)：macOS + Windows 双机协作（clone、分工、冲突、Windows 环境）
- [packaging/WINDOWS-SETUP.md](packaging/WINDOWS-SETUP.md)：Windows 端 Git 接入（凭据、行尾、验收与冲突处理）
- [tools/preflight.sh](tools/preflight.sh)：本机自检（仓库状态 → 独立目录构建 → macOS 启动冒烟）
- [docs/DECISIONS.md](docs/DECISIONS.md)：架构与交互的决策记录（接手前先读）
- [分支命名与归属](docs/DECISIONS.md#四分支命名与归属)：平台专属分支、共享层改动与跨平台提交的归属约定

## 第三方与许可

- **系统 WebKit**：macOS 自带框架，不随包分发。
- **WebView2 Runtime**：Windows 由系统/用户安装的 Evergreen Runtime 提供，绿色包不随包分发；
  安装版在缺少运行时时提供默认勾选的可选任务，联网下载官方安装器并静默安装（需一次管理员授权）。
- **Sparkle 2**：旧壳 macOS 自动更新框架，MIT 许可；`resources/Sparkle.framework`（不随仓库分发），构建旧壳时拷入 `.app/Contents/Frameworks/`；Fenestra 壳不链接。
- **JetBrains Mono**：SIL Open Font License 1.1；仓库内 [resources/fonts/OFL.txt](resources/fonts/OFL.txt)，
  发布包内 `licenses/JetBrainsMono-OFL.txt`。

## 许可证

Mote 以 **GNU Affero General Public License v3.0（AGPL-3.0）** 发布，完整条文见仓库根目录的 [LICENSE](LICENSE)。

自 v0.3.0 起采用 AGPL-3.0；更早的版本为 GPL-3.0，已发布版本的授权不受影响。
