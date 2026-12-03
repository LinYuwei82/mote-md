# Windows 启动性能测量与优化方案

> 测量日期：2026-11-30  
> 测试机：i5-12600K / 32 GB / Windows 11 专业版 26300 / GameViewer 虚拟显示适配器  
> 被测版本：Mote 1.0.36（`6405a12`，Release / MSVC 14.44）  
> WebView2 Runtime：158.0.4370.45  
> 本文只包含测量结果与方案，没有提交任何产品代码改动；测量用的临时打点在测完后已从远端工作区还原。
>
> **落地状态（2026-12-03 核对）**：1.0.37 已落地第 4.3 节「空白文档快路径」与第 4.4 节「mermaid / 字体稳定外部文件」，并在 release-notes-1.0.37 记录热启动 340→297 ms、冷启动 531→475 ms；1.0.40 未按本方案重新测量。

## 0. 结论先行

| 指标 | 热启动（中位数） | 冷启动（中位数） |
| --- | ---: | ---: |
| 进程创建 → 主窗口可见 | **80 ms** | **115 ms** |
| 进程创建 → 内容首屏可见 | **327 ms** | **476 ms** |
| 窗口可见 → 内容首屏（白窗时长） | **247 ms** | **358 ms** |

- **最大瓶颈是 WebView2 浏览器进程 / 控制器启动**：热启动 203 ms、冷启动 343 ms，占总时长的 **62% / 72%**。这是 WebView2 进程启动成本，不是 Mote 自身业务代码。
- 第二块是 **导航 + 渲染器启动**：`Navigate` → `NavigationCompleted` 热 84 ms、冷 69 ms；其中页面自身（内联的 CSS/JS）只多出约 **16 ms**，其余约 68 ms 是 WebView2 导航/渲染器进程的固定地板。
- 页面拼装（读 3 个文件、base64 字体、写临时 HTML、拷贝 mermaid）热 11 ms、冷 32 ms。
- `ready` 之后到内容首帧还有 29 ms（热）/ 37 ms（冷），主要来自空白文档的空 `setMarkdown` 往返和两帧 rAF。
- 进程创建 + 加载器只有 9 ms（热）/ 14 ms（冷），不是问题。

**判断**：如果不改应用生命周期，纯代码优化大概能拿回 **50–80 ms**，热启动大致到 **260–290 ms**，冷启动到 **390–420 ms**。  
**如果接受“关闭窗口后进程常驻/托盘”**，后续每次打开可复用已热的 WebView2 浏览器进程；同进程第二个窗口实测从创建到首帧约 **101 ms**（n=1，指示值），相当于比当前热启动少约 **220 ms**、比冷启动少约 **370 ms**（仅首次启动除外）。这是唯一能带来“数量级”改善的方向。

---

## 1. 测量口径与方法

### 1.1 链路节点

在 Windows 构建里加了 `MOTE_PERF=1` 才生效的打点，默认零开销：

| 节点 | 打点 | 说明 |
| --- | --- | --- |
| 进程启动 | 外部 `Start-Process` 前记录 t0 + `win:proc_entry` | t0 到 `wWinMain` 之间包含 CreateProcess 与加载器 |
| 窗口创建/显示 | `win:class_registered` / `win:window_created` / `win:show_begin` / `win:show_done` / `win:window_shown` | 拆分 `CreateWindowEx`、键盘钩子、`ShowWindow`、`UpdateWindow` |
| WebView2 运行时探测 | `win:runtime_probe` / `win:env_call` | `GetAvailableCoreWebView2BrowserVersionString` |
| WebView2 环境 | `win:webview_env` | `CreateCoreWebView2EnvironmentWithOptions` 回调 |
| WebView2 控制器/实例 | `win:webview_controller` | `CreateCoreWebView2Controller` 回调 |
| 页面拼装 | `win:page_read` / `win:page_inlined` / `win:mermaid_ready` / `win:page_written` | 读 `editor.html/css/js`、base64 字体、替换占位符、写临时页、拷贝 mermaid |
| 导航 | `win:navigate` → `win:nav_finish` | `Navigate()` 到 `NavigationCompleted` |
| 前端 ready | `core:ready_msg` + JS `PERF page_scripts` | 页面脚本执行完、`postMessage({type:'ready'})` |
| 首屏可见 | JS `PERF first_paint` | 首次 `setMarkdown` 挂载后连续两帧 `requestAnimationFrame` 的时间戳 |

原生与前端都输出 `epoch`（Unix ms），因此可以按墙钟把两段时钟拼到同一条时间线上，外部 t0 也只用于计算 CreateProcess 到 `wWinMain` 的差。

> 首帧口径说明：`first_paint` 用双 rAF，等价于“下一次绘制之后”，比严格意义上的首帧晚约 1 帧（≈16.7 ms）。下文所有“首屏”都按这个口径，真实首帧可能早约 16 ms。

### 1.2 冷启动 / 热启动定义

- **冷启动**：每次运行前清空 Windows standby 内存列表（实测从 13 GB（首次）或约 250 MB（后续）降到 0–2 MB），保留 WebView2 用户数据目录。这是“重启后首次启动”的可控近似：文件缓存冷了，但 WebView2 配置还在。
- **热启动**：保留 WebView2 配置与系统缓存，连续启动；先跑 2 次预热，不计入统计。
- 每种场景 **n=7**，取中位数；同时记录最小/最大值观察波动。
- WebView2 数据目录用 `MOTE_WEBVIEW2_DATA` 指到独立目录，避免污染真实用户配置。
- 应用由**控制台会话 1 中的计划任务**启动（不是 SSH 的 session 0）。SSH 里直接启动 WebView2 控制器会失败，必须跑在交互会话。

### 1.3 环境注意事项

- 显示适配器是 **GameViewer 虚拟显示器**，不是物理 GPU；首帧/显示相关数字可能比本地物理 GPU 略高，但冷热对比仍然有效。
- 机器上有其他 WebView2 应用在后台运行；每次测量只清理使用本测试数据目录的 `msedgewebview2.exe`。
- 测试机安装目录里另有 1.0.32 的旧安装；本次统一用 **1.0.36 源码 Release 构建**（含“启动默认打开空白文档”的改动）测量，避免旧版本差异。
- 冷启动是“清 standby”的代理口径，不是真正重启；真正重启还会叠加登录期后台负载，可能更慢。首次安装、首次生成 WebView2 配置的更慢场景没有纳入本次口径。

---

## 2. 测量结果

### 2.1 分段中位数（ms）

| 段 | 热启动 | 冷启动 | 备注 |
| --- | ---: | ---: | --- |
| 进程创建 → `wWinMain` | 9 (8–11) | 14 (12–15) | CreateProcess + 加载器 |
| `wWinMain` → WebView2 环境就绪 | 9 (9–11) | 13 (12–15) | 含运行时探测、环境创建 |
| WebView2 环境 → 控制器就绪 | **194 (189–215)** | **330 (319–339)** | 浏览器进程启动的主要成本 |
| 控制器 → 页面写完（拼装） | 11 (10–13) | 32 (21–70) | 读文件、字体 base64、写临时页、拷 mermaid |
| 导航 → `NavigationCompleted` | 84 (76–87) | 69 (50–77) | 含渲染器进程启动 |
| 导航 → 前端 ready | 76 (70–79) | 50 (41–62) | 与上一行有重叠；ready 略早于 nav_finish |
| 前端 ready → 内容首帧 | 29 (25–34) | 37 (24–39) | 空 `setMarkdown` + 双 rAF |
| **总计：t0 → 内容首帧** | **327 (317–357)** | **476 (458–498)** | |
| 参考：t0 → 窗口可见 | 80 (74–82) | 115 (104–131) | `ShowWindow` 完成 |
| 参考：窗口可见 → 内容首帧 | 247 (242–275) | 358 (345–383) | 用户看到的白窗时长 |
| 参考：首次 `ShowWindow` 本身 | 51 (47–54) | 60 (53–82) | 与 WebView2 启动并行，不在内容关键路径上 |

单次总时长分布：

- 热启动：320 / 357 / 330 / 323 / 317 / 327 / 344 ms → 中位数 **327 ms**
- 冷启动：458 / 473 / 498 / 476 / 464 / 487 / 485 ms → 中位数 **476 ms**

冷启动比热启动多约 **149 ms**，主要来自控制器启动（+136 ms）和页面拼装/磁盘读取（+21 ms），而不是前端 JS。导航段冷启动反而快约 26 ms（可能是浏览器后台初始化在控制器阶段已经完成），这是观察到的现象，不作为优化依据。

### 2.2 补充实验 A：最小页面地板

把临时页面换成一个只有 `<body>probe</body>` 的最小 HTML（仍走同一套 WebView2 启动与 `Navigate`），热启动 n=5：

| 指标 | 当前内联页 | 最小页 |
| --- | ---: | ---: |
| 控制器 → 导航（拼装） | 11 ms | 9 ms |
| `Navigate` → `NavigationCompleted` | 84 ms | **68 ms** |

结论：**内联的 CSS/JS 只给导航增加约 16 ms**，68 ms 左右是 WebView2 导航/渲染器进程的固定地板。把 900 KB 页面改成静态资源直出，收益上限大约就是“拼装 11–32 ms + 导航 10–16 ms”，不是上百毫秒。

### 2.3 补充实验 B：同进程第二个窗口

启动后通过 `MOTE_COMMAND=newwindow` 在 700 ms 后开第二个窗口，复用同一个 Mote 进程和已热的 WebView2 浏览器进程（n=1）：

| 指标 | 第一个窗口 | 同进程第二个窗口 |
| --- | ---: | ---: |
| WebView2 环境回调 | 9 ms | 约 1–2 ms |
| 环境 → 控制器回调 | 194 ms | **约 25 ms**（墙钟，含 `ShowWindow`） |
| `ShowWindow` | 51 ms | 20 ms |
| 导航 → ready | 76 ms | 40 ms |
| ready → 首帧 | 29 ms | 27 ms |
| 从窗口开始创建 → 首帧 | ≈ 310 ms | **≈ 101 ms** |

这就是“常驻进程”方案的数据依据：**WebView2 浏览器进程一旦活着，新窗口的内容首屏可以从 327 ms 降到约 100 ms。** 该实验只有 1 次，作为方向性证据，不作为正式中位数。

---

## 3. 瓶颈判断

1. **WebView2 浏览器进程启动（首要瓶颈）**  
   环境创建本身只要 9–13 ms，但控制器回调要再等 194 ms（热）/ 330 ms（冷）。同进程第二窗口只要约 25 ms，说明这 194/330 ms 几乎全是“启动一个新的 WebView2 浏览器进程”，不是每个控制器固有的开销。

2. **导航/渲染器进程地板（约 68 ms）**  
   即使页面只有 `<body>probe</body>`，`Navigate` 到 `NavigationCompleted` 仍要 68 ms。真正能通过改页面拿回的只有内联页面多出的约 16 ms。

3. **`ready` 后的空文档往返（29 / 37 ms）**  
   空白启动也要等前端 ready，再由原生下发一次 `setMarkdown("")`，然后等两帧才认为首屏可见。这次空注入本身只有 1.5 ms，但整个“ready → 注入 → 渲染 → 两帧”尾巴约 29–37 ms。

4. **页面拼装（11 / 32 ms）**  
   每次启动读 `editor.html` + `editor.css` + `editor.js`，把 276 KB 字体 base64 成 369 KB，拼成约 900 KB 临时 HTML，再拷贝 3.3 MB 的 `mermaid.min.js` 到 `%TEMP%`（退出时删除，所以每次启动都重拷）。冷启动时这一段会涨到 32 ms。

5. **窗口显示（51 / 60 ms）不是内容关键路径**  
   `ShowWindow` 确实阻塞 UI 线程 51–60 ms，但它与 WebView2 浏览器启动并行；控制器回调要 194/330 ms，远晚于窗口显示。优化它只能让“白窗出现得更早/更晚”，不能明显提前内容首屏。

6. **进程创建/加载器（9 / 14 ms）**  
   占比很小，不值得为它做延迟加载或打包裁剪。

---

## 4. 优化项

评分口径：

- **预期收益**：以本次实测分段为基准；未单独验证的会标注“待 A/B”。
- **实现代价**：低 / 中 / 高。
- **风险**：功能、兼容、安全、维护成本。
- **共享代码**：是否需要改 macOS/Windows 共用代码（`core/`、`resources/web/` 公共部分）。

### 4.1 P0：关闭窗口后进程常驻，复用已热的 WebView2

**做什么**  
关闭最后一个窗口时不退出进程，而是隐藏窗口/进入托盘；下次双击 `.md` 或启动 Mote 时，沿用现有的单实例转发，让常驻进程直接开新窗口。也可以提供“退出 Mote”菜单项和空闲 N 分钟后自动退出。

**预期收益**  
后续每次打开从 **327 ms → 约 101–120 ms**（热），冷启动后的后续打开从 **476 ms → 约 110–130 ms**。首次冷启动不变。收益来自实测的同进程第二窗口 101 ms。

**实现代价**：中。  
需要：托盘图标/退出入口、末窗关闭改为隐藏、隐藏窗口的文档/未保存状态处理、更新重启与单实例转发的交互、内存占用说明。

**风险**：中高。  
- 用户会看到一个“关不掉的后台进程”，需要产品决策和清晰入口；  
- 常驻 WebView2 会多占浏览器进程内存（本次未测，通常数十到上百 MB）；  
- 隐藏窗口仍持有文档和撤销栈，退出/更新路径要重新梳理；  
- 仅 Windows 需要改，macOS 本来就是“关窗不退出”的平台习惯。

**共享代码**：否，主要改 `shell/win/main.cpp`、`main_window_*`、`menus`。现有的单实例转发逻辑可以直接复用。

**建议**：如果产品接受“关闭到托盘”，这是第一优先级；如果不接受，不要用“偷偷常驻”的方式实现。

---

### 4.2 P1：静态资源直出，去掉每次启动的拼装与内联

**做什么**  
Windows 端用 `ICoreWebView2_3::SetVirtualHostNameToFolderMapping` 把应用 `web/` 目录映射成固定 origin，导航到静态 `editor.html`；CSS/JS/字体/mermaid 都改成外部资源，不再每次读文件、base64、拼 900 KB 临时 HTML。文档 `<base>` 在注入正文前动态设置，或按文档目录做第二套 host 映射。

**预期收益**  
热启动约 **15–25 ms**（拼装 11 ms + 内联页面多出的约 16 ms，部分重叠）；冷启动约 **25–40 ms**（拼装 32 ms 为主，导航地板 68 ms 不变）。

**实现代价**：中高。  
要重写 Windows 的 `build_page` 路径，处理文档目录的读权限/映射、相对图片、`<base>` 时序、mermaid 懒加载路径，并补一套 Windows 专用静态页面，避免影响 macOS 的内联路径。

**风险**：中。  
- 任意文档目录映射到虚拟 host 会触及现有“读权限作用域”规则，安全边界要重新审视；  
- 相对图片/链接解析容易回归；  
- 需要 Windows/macOS 两套页面生成逻辑并存，维护成本上升。

**共享代码**：部分。`resources/web/editor.html` 是两端共用的，建议新增 Windows 专用静态页，而不是直接改共用文件；`core/` 的注入逻辑可不动。

---

### 4.3 P1：空白文档首屏快路径

**做什么**  
启动空白文档时，不再等前端 `ready` 后由原生下发一次 `setMarkdown("")`。让前端在页面加载时自己初始化一个空块和光标，原生 ready 后只做聚焦/状态栏，首帧不再依赖一次脚本往返。

**预期收益**  
约 **20–30 ms**（当前 ready → 首帧 29 ms 热 / 37 ms 冷，保留必要的渲染帧后仍能省 20 ms 左右）。

**实现代价**：低–中。  
改 `core/editor_controller_docs.inc` 的首次空白路径和前端初始化；要保证空块、光标、目录、脏标记、撤销基线都与现在一致。

**风险**：中。  
影响两端共用逻辑，macOS 要做回归；空文档的光标/焦点/“未修改”状态容易出细节问题。

**共享代码**：是。`core/editor_controller_docs.inc`、`resources/web/src/00-boot.js` / `80b2-mermaid-init.js` 都是两端共用。

---

### 4.4 P1：字体与 mermaid 不再每次内联/拷贝

**做什么**  
- 字体改为 `@font-face` 引用 `fonts/JetBrainsMono-Light.ttf`（配合 4.2 的虚拟 host 或可读的文件 URL），不再每次 base64 276 KB。  
- mermaid 临时文件改到稳定路径并跨启动复用，不再每次启动拷 3.3 MB、退出删除；或者同样走虚拟 host 直接引用 `web/mermaid.min.js`。

**预期收益**  
约 **3–8 ms**（字体 base64/CSS 解析 + mermaid 拷贝）。单独做收益不大，建议并入 4.2 一起做。

**实现代价**：低。  
**风险**：低–中（字体加载闪动、临时文件清理、权限）。  
**共享代码**：否，字体和 mermaid 路径都在 `shell/win`；前端 mermaid 加载逻辑共用但不需要改协议。

---

### 4.5 P2：WebView2 启动参数 A/B

**做什么**  
通过 `ICoreWebView2EnvironmentOptions::put_AdditionalBrowserArguments` 试一组启动参数，例如关闭后台网络/组件更新/首次运行引导、关闭 Edge 侧边栏等非编辑器功能：`--no-first-run --disable-background-networking --disable-component-update --disable-features=...`。每项都用本次同一套打点做 A/B，不靠感觉。

**预期收益**：待 A/B，估计 **0–20 ms**，冷启动可能更明显。  
**实现代价**：低。  
**风险**：中。参数可能影响页面能力、更新、安全策略；必须逐项验证，不能一把梭。

**共享代码**：否，仅 `shell/win/web_host_view_init.inc`。

---

### 4.6 P2：把非关键启动工作后移到首帧之后

**做什么**  
更新检查、最近文件菜单、主题查询、调试日志、键盘钩子等，能延后就延后到首帧之后；至少不要让它们在 WebView2 启动期间争抢 UI 线程/磁盘。

**预期收益**：未单独测量，估计 **0–10 ms**，更多是降低抖动。  
**实现代价**：低。  
**风险**：低（注意键盘快捷键要在窗口可交互前就绪）。  
**共享代码**：否，主要在 `shell/win/main_window_*`。

---

### 4.7 P2：`ShowWindowAsync` / 先显示骨架，改善“白窗”感知

**做什么**  
把同步 `ShowWindow` 换成 `ShowWindowAsync`，或先显示一个轻量骨架/加载态，让窗口更早出现；内容首屏时间不变。

**预期收益**：窗口可见从 **80 ms → 可能 30–40 ms**（感知收益）；内容首屏不变。  
**实现代价**：低（`ShowWindowAsync`）到中（骨架窗口）。  
**风险**：中。焦点/激活顺序、首帧闪白、窗口动画可能变化，需要实测。

**共享代码**：否，仅 Windows。

**注意**：`ShowWindow` 的 51–60 ms 当前与 WebView2 启动并行，不在内容关键路径上；这项只改善“窗口多久出现”，不要期待它降低 327/476 ms。

---

### 4.8 P2：前端产物压缩/分包

**做什么**  
对 `editor.js` / `editor.css` 做压缩（当前 379 KB / 143 KB 基本是源码形态），或把首屏不需要的模块延后。

**预期收益**：约 **5–15 ms**（页面脚本执行只有约 2–3 ms，主要是解析/传输字节；导航地板 68 ms 不变）。  
**实现代价**：中。需要在现有“cmake 直接拼接、不依赖 Node”的构建链里引入压缩步骤，或发布时预处理。  
**风险**：低–中（source map/调试、构建可重复性）。  
**共享代码**：是，`resources/web/` 产物两端共用。

---

### 4.9 P3：部署层优化（不改代码）

- 给 `Mote.exe`、`WebView2Loader.dll` 和 `web/` 目录加 Microsoft Defender 排除项（安装器可选），可改善冷启动的扫描开销；本次未量化。
- 代码签名可减少 SmartScreen 首次启动等待，但不影响进程内计时。
- 固定版本 WebView2 Runtime（随包分发）能控制版本与磁盘局部性，但会增大包体，且不消除浏览器进程启动成本。

---

## 5. 推荐路线与预期

### 路线 A：不改生命周期（保守）

按 4.3 → 4.4 → 4.2 → 4.6 的顺序做，预期：

| 场景 | 当前 | 预期 |
| --- | ---: | ---: |
| 热启动 | 327 ms | **约 260–290 ms** |
| 冷启动 | 476 ms | **约 390–420 ms** |
| 白窗时长（热） | 247 ms | 约 200–230 ms |

这是纯代码优化能达到的合理区间；再往下就会撞到 WebView2 浏览器启动（194/330 ms）和导航地板（68 ms）。

### 路线 B：接受常驻（推荐优先评估）

先做 4.1，再做路线 A 的静态资源与空白快路径：

| 场景 | 当前 | 预期 |
| --- | ---: | ---: |
| 首次冷启动 | 476 ms | 约 400–430 ms |
| 后续打开（热/冷） | 327 / 476 ms | **约 100–130 ms** |
| 白窗时长（后续） | 247 / 358 ms | 约 50–80 ms |

### 不建议优先投入

- 进程启动/加载器优化（只有 9/14 ms）；
- 单纯压缩 mermaid（它已经懒加载，不在启动关键路径）；
- 为 `ShowWindow` 做复杂原生绘制优化（与 WebView2 启动并行，收益感知有限）。

---

## 6. 未验证项与风险

1. **跨进程复用 WebView2 浏览器进程**：同进程第二窗口已验证约 101 ms；如果做独立常驻 helper，需要验证“两个进程共用同一 user data folder 是否能共享浏览器进程”，本次没有验证。更稳妥的是让 Mote 自己常驻。
2. **真正的重启冷启动**：本次用清 standby 代理；真正重启还会叠加登录期负载、Defender 全盘扫描等，冷启动数字可能更高。
3. **首次安装/首次生成 WebView2 配置**：本次保留了 WebView2 配置目录，未测“第一次运行”场景。
4. **虚拟显示器**：GameViewer 虚拟显示适配器可能影响 DWM/首帧时间；换物理显示器需要复测。
5. **macOS 回归**：4.3、4.8 会改共用代码，必须同时回归 macOS；4.1、4.2、4.4、4.5、4.6、4.7 可以只改 Windows。
6. **测量打点开销**：`MOTE_PERF` 默认关闭，测量时每条约一次 `fprintf` + 一次 JS `postMessage`，对 300 ms 量级的影响在 1 ms 以内；首帧双 rAF 口径本身晚约 1 帧。

---

## 附录 A：复现方式

测量时在 Windows 侧使用：

```bat
set MOTE_PERF=1
set MOTE_LOG=D:\temp\moteperf\run.log
set MOTE_WEBVIEW2_DATA=D:\temp\moteperf\wv2
D:\projects\mote-md\build\windows\Mote.exe
```

- 冷启动：运行前用 `NtSetSystemInformation(SystemMemoryListInformation, MemoryPurgeStandbyList)` 清 standby；保留 `MOTE_WEBVIEW2_DATA`。
- 热启动：连续启动，保留配置与系统缓存。
- 首帧：`MOTE_PERF=1` 时前端在首次 `setMarkdown` 后打 `PERF first_paint`。
- 原始日志在测试机 `D:\temp\moteperf\`（本次测量用临时计划任务在控制台会话 1 启动，测完已删除计划任务并还原源码）。

## 附录 B：打点位置

- 原生计时头：[core/perf.h](../core/perf.h)
- Windows 入口：[shell/win/main.cpp](../shell/win/main.cpp)
- WebView2 初始化：[shell/win/web_host_view_init.inc](../shell/win/web_host_view_init.inc)
- 页面拼装/导航：[shell/win/web_host_view_page.inc](../shell/win/web_host_view_page.inc)
- 窗口创建/显示：[shell/win/main_window_window.inc](../shell/win/main_window_window.inc)
- 控制器 ready/注入：[core/editor_controller_message.inc](../core/editor_controller_message.inc)、[core/editor_controller_docs.inc](../core/editor_controller_docs.inc)
- 前端初始化/首帧：[resources/web/src/80b2-mermaid-init.js](../resources/web/src/80b2-mermaid-init.js)、[resources/web/src/00-boot.js](../resources/web/src/00-boot.js)
