# 设计：Windows Fenestra 关于页接入框架 AboutOptions

> 状态：**已裁定并批准（2026-12-04，用户选定「接入框架 AboutOptions」），已落码 `b1c2ece`；待 CI 编译验证与真机 G 组验收（§6）**
> 来源：docs/DECISIONS.md「Windows 关于页差异实机确认」条目（原要求「翻转默认发布链前定口径」，
> joint-flip 已先行执行，本设计为追认关闭）。
> 不涉及：旧壳 `shell/win/`（线上回退通道，继续手写 `about_dialog`）、macOS 两端、guard/manifest 链路。
> §7 口径同步（DECISIONS/README/技术方案 关于页行）在真机验收绿后随发布提交执行。

## 1. 背景（实证，均对 HEAD `388fa0a` + fenestra pin `a2aec74` 核对）

- Fenestra Windows 的 `app.about` 仍路由到手写对话框：菜单项
  `shell/fenestra_win/mote_fenestra_win_menu.cpp:256-260`，分发
  `shell/fenestra_win/mote_fenestra_win_shell.cpp:1755-1757` 调 `show_about_dialog(hwnd)`；
  `main.cpp` 未配置 `config.about`。
- 手写 `shell/win/about_dialog.cpp` 内容：图标 / Mote / `版本 x.y.z (build)` / 版权 / 官网链接 /
  检查更新… / 关闭（内联模态循环）。**无更新状态、无诊断信息、无框架版本**。
- Fenestra macOS 已定稿形态为纯框架接入（`shell/fenestra_mac/main.mm:352-373`）：
  `AboutOptions` 注入版本/构建/诊断路径/品牌 + `extra_fields`（版权、更新通道、安装形态）+
  `links`（官网与下载）+ `actions`（检查更新…）+ `update_status` 桥；检查完成后经
  `set_update_status` 写回让框架重渲染（「路径一」，main.mm:398-401）。两端文案已分叉。
- 框架能力（fenestra `a2aec74`）：`AboutOptions`/`AboutService` 为 `fns::kernel` 平台无关代码；
  `Runtime::show_about_window()`（src/kernel/runtime_about.cpp:89）开 560×680 非 resizable 独立
  WebView 窗口（`app://localhost/__fenestra/about.html`），**已开则复用聚焦**；内置命令
  `about.info` / `about.open` / `about.action`（动作 ExecOn::Main，UI 线程执行）。
- 状态源两端共用：`modules/update/include/mote/update_engine.h:139` `UpdateEngine::status()` 返回
  `UpdateCheckSnapshot`；Windows 进程级实例在 `shell/win/updater_win_adapters.inc:186-217`
  （`EngineBundle`，含 engine 与 hwnd 构造依赖）。安装形态已有运行时判定
  `running_installed_copy()`（同目录 exe 有无 `unins000.exe`，updater_win_support.inc:121-122）。
- Windows 端**无文件日志落盘**（`shell/win`、`shell/fenestra_win` 无 fopen/.log 路径），与 mac 的
  `~/Library/Logs/Mote` 诊断路径不对等。

## 2. 方案（裁定采纳 A）

A. **接入框架 `AboutOptions`**（本节）：与 mac 同模式，`about_dialog` 退为旧壳回退通道专用。
B. 保留手写对话框：接受长期分叉。已否决——正是 DECISIONS 要避免的状态。
C. 手写对话框补字段：重复造框架已有的轮子，双端仍分叉。已否决。

## 3. 接线设计（mote 侧，全部落 Fenestra Windows 目标）

### 3.1 `updater_win` 增加三个只读/挂接接口（公共头 `shell/win/updater_win.h`）

旧壳与 Fenestra 共用 `updater_win.cpp` 编译单元，新增接口为 additive，旧壳不调用：

- `bool is_installed_copy()`：转发 `running_installed_copy()`（供安装形态字段）。
- `UpdateCheckSnapshot last_update_snapshot()`：bundle 已建则返回 `engine->status()`；
  **未建（从未检查）返回默认 `NotChecked` 快照，不触发 bundle 构造**（避免在无 HWND 上下文造引擎）。
- `void set_update_check_finished_hook(std::function<void()>)`：引擎处理完一次检查结果
  （`handle_update_message` 交回引擎之后）调用；Fenestra 侧用它写回新状态。默认空，不影响旧壳。

### 3.2 `config.about` 注入（`shell/fenestra_win/main.cpp`，对齐 mac 字段序）

- `app_version = MOTE_VERSION`、`build_number = std::to_string(MOTE_BUILD)`（与 mac 同源宏）；
- `diagnostics_path` **留空**：Windows 无文件日志，默认页隐藏该行（已知与 mac 差异，见 §5）；
- `brand.product_name = "Mote"`、`copyright = "© 2026 xiaotu · 小兔在线"`；`icon_url` 不设置
  （与 mac 一致；旧手写对话框的图标随形态更换消失，属已接受观感变化）；
- `update_status = [] { return CurrentAboutUpdateStatus(); }`——仿 mac `main.mm:39-`，把
  `last_update_snapshot()` 的 `UpdateCheckOutcome` 映射到 `fns::kernel::UpdateCheckResult`，
  纯只读快照、不触发检查；
- `extra_fields`：`{"版权", …}`、`{"更新通道", "stable"}`、
  `{"安装形态", is_installed_copy() ? "安装版（静默升级）" : "绿色版（解压覆盖）"}`；
- `links`：`{"官网与下载", "https://dl.xiaotu.online/mote/"}`（与 mac、旧对话框同 URL）;
- `actions`：`{"mote.check_updates", "检查更新…", "", handler}`，handler UI 线程执行
  `mote::win::check_for_updates_now(<活动 shell hwnd>)`（App::activeShell 已在壳层可得）。

### 3.3 菜单路由改写（`mote_fenestra_win_shell.cpp:1755-1757`）

`app.about` → `runtime().show_about_window()`；App 构造已持 `Runtime&`（main.cpp:63-69），无需新句柄。
菜单项文案与位置不变（文件菜单底部）。删除本文件对 `about_dialog.h` 的 include。

### 3.4 状态写回（对齐 mac「路径一」）

wWinMain 里装配后注册
`mote::win::set_update_check_finished_hook([&runtime]{ runtime->about().set_update_status(CurrentAboutUpdateStatus()); })`。
引擎在 UI 线程处理结果（`WM_APP+8`），与 `AboutService::set_update_status` 的写线程约束一致。

### 3.5 构建组成（`native/CMakeLists.txt`）

`MoteFenestraWin` 目标源列表去掉 `shell/win/about_dialog.cpp`（现 :360）；旧壳目标（:251）保留。
`about_dialog.h/.cpp` 文件本身不删（旧壳在用）。

## 4. 行为变化与风险

- **模态 → 非模态独立窗口**：旧手写对话框是内联模态循环；框架关于页为独立窗口（已开复用聚焦），
  打开期间可继续操作主窗。属形态切换的一部分，验收记录需注明。
- **WebView2 依赖面 +1**：关于页跑在第二个 WebView 上。框架多窗口（每窗独立 WebView/IPC）与
  `windows-fenestra` CI 冒烟已覆盖基础；发布包 `WebView2Loader.dll` 同层门禁已在位。
- **「复制诊断信息」内容差异**：Windows 无日志路径行，诊断文本比 mac 少一项——框架按数据渲染，无需特殊处理。
- **回退通道不受影响**：旧壳 `Mote.exe`（`-WinUpdate legacy`）仍走手写 `about_dialog`。

## 5. 与 mac 端显式认可的差异（不算分叉项）

| 项 | mac Fenestra | Windows Fenestra（本设计） |
|---|---|---|
| 诊断路径 | `~/Library/Logs/Mote` | 空（无文件日志） |
| 安装形态 | 「Fenestra 原生更新 / DMG 手动下载」 | 运行时判定 安装版/绿色版 |
| 检查更新触发 | `MoteUpdater` 完成回调 | `set_update_check_finished_hook` |

## 6. 验收判据（G 组，发布机 Win11 26300 真机）

1. 文件 → 关于 Mote…：打开框架关于页，版本/构建与 `VERSION.txt`/`BUILD.txt` 一致，框架版本非空，
   版权/更新通道/安装形态/官网链接齐全；安装版与绿色版目录各验一次形态文案。
2. 更新状态桥：从未检查 → 显示未检查；「检查更新…」→ 检查完成弹窗后，关于页状态变为
   「已是最新 / 有新版本（含版本号）」，无需重开窗口。
3. 重复打开复用同一关于窗（聚焦不新建）；关关于窗不影响主窗 dirty 与编辑状态。
4. 非模态确认：关于页打开时主窗可输入。
5. 负例：断网点「检查更新…」→ 关于页显示失败态（错误原因来自快照），主窗无卡死。
6. 旧壳回归：`-WinUpdate legacy` 构建出的 `Mote.exe` 关于仍为手写对话框（只验打开一次）。
7. `ctest`（fenestra 3 项）与 CI `windows-fenestra` job 全绿；无新增编译警告。

## 7. 口径同步清单（实施提交时一并）

- docs/DECISIONS.md：条目改为「已裁定接入，实施提交 `<hash>`」；
- README.md「关于 Mote」段与 docs/技术方案.md 壳差异表「关于页」行：Fenestra Windows 改框架关于页；
- docs/实机验收-Windows-Fenestra-*：新增 G 组记录页（或续写当日页）。
