# 实机验收：Windows 关于页接入框架 AboutOptions（G 组）

- 状态：**已执行（2026-12-05）**——G1b/G5/G6/G7 绿；G1a ◐（内容绿、标题被 G-A 挡）；G4 ◐（非阻塞绿、输入判据待人工）；G2 ☒（G-C）；G3 ☒（G-B）。缺陷与 harness 修口见「问题记录」，待口径裁定后处理。
- 设计页：[设计-Windows关于页接入框架AboutOptions.md](设计-Windows关于页接入框架AboutOptions.md)
- 代码基线：`b1c2ece`（实现）+ `225c30b`（文档），CI windows-fenestra 全绿（run 47277169406）
- 环境：发布机 Win11 26300，`C:\Users\Lin\dev\mote-fenestra-acceptance\`，测试版本 1.0.41 / build 901（本地链路，永不发布）
- 脚本：`tools/release/acceptance/15_g_prep.ps1`、`16_g_launch.ps1`、`17_g_probe.ps1`（PS 5.1，含中文已存 UTF-8 BOM）

## 与 A–F 组的差异约定

- G 组便携树解压到独立的 `g\portable\`（D 组自换后 `$root\portable` 已是 902，不可复用）。
- 框架关于窗与旧壳关于框同题「关于 Mote」，探针按窗口类区分：框架=`FenestraWindow`，旧壳=`MoteAboutDialog`。
- 断网负例用 `MOTE_UPDATE_URL` 指向关闭端口（127.0.0.1:9）模拟，不真断发布机网络。
- 旧壳回归必须走 `build\windows\Mote.exe` 顶层精确路径并校验 `MoteAboutDialog` 标记：build 树内存在 Fenestra 产物改名而来的 `Mote.exe` 暂存副本，递归找最新会误启 Fenestra 壳（15/16 已按此实现；实测若探针在 legacy 场景看到 class=`FenestraWindow` 的关于窗即为误启信号）。

## 执行顺序与判据

准备（一次）：

```powershell
cd C:\Users\Lin\dev\mote-fenestra-acceptance\mote\tools\release\acceptance
.\15_g_prep.ps1        # 需出现 G_PREP_OK；若提示 8000 未监听，先跑 serve_accept.bat
```

| # | 项 | 操作 | 判据 | 结果 |
|---|----|------|------|------|
| G1a | 框架关于页内容（绿色版） | `.\16_g_launch.ps1 -Target portable -Update local -ResetCheckState`；手动「文件→关于 Mote…」；`.\17_g_probe.ps1` | 探针 `FRAMEWORK_ABOUT_COUNT=1`、THICK=False（尺寸记实测，目标机 DPI 缩放下 GetWindowRect 会虚拟化，560x680 只作参考不作硬断言）；肉眼核对：版本 1.0.41 / 构建 901、框架版本非空、版权、更新通道 stable、安装形态=「绿色版（解压覆盖）」、官网与下载链接可点 | ◐ 内容断言全绿（UIA 全字段：1.0.41/901/0.1.0/stable/绿色版（解压覆盖）/版权/链接/按钮，见 uia_dump2.log）；THICK=False 实测成立（探针误报另记）；**标题栏 =「Mote」≠「关于 Mote」→ 缺陷 G-A**（fenestra 侧，见问题记录） |
| G1b | 安装形态文案（安装版） | `.\16_g_launch.ps1 -Target installed -Update local -ResetCheckState`；开关于页 | 安装形态=「安装版（静默升级）」，其余同 G1a | ☑ 安装形态=「安装版（静默升级）」+ 版本字段全对（g1b.log）；同受 G-A 标题覆盖影响 |
| G2 | 状态桥（不重开窗） | 承 G1a：关于页初始显示未检查；点关于页内「检查更新…」 | 等待数秒后关于页就地刷新为「有新版本 1.0.42」（serve 上 902 清单）；无需重开关于页 | ☒ **缺陷 G-C**（mote 侧）：点击后引擎检查确实执行（注册表 LastUpdateCheck 即时更新）但页面不就地刷新——hook 缺 `refresh_about_window()`；数据通路本身正常（检查完成后首次开页显示「发现新版本 1.0.42」+ 时间戳，g2_full.log） |
| G3 | 复用 + 不扰 dirty | 主窗输入若干字符不保存（标题现未保存标记）；关关于页再重开两次；`.\17_g_probe.ps1` | 关于窗始终 1 个（计数不因重开增加）、聚焦回该窗；关关于页后主窗未保存标记仍在、内容未丢 | ☒ 复用 ✓（两次触发 2013 恒 1 窗，g3b2.log——#18 复用修复在新 pin 生效）；**关关于页 → 整进程 2s 内退出（主窗同亡）→ 缺陷 G-B**（fenestra 侧，见问题记录），dirty 不扰断言因进程死亡无法执行 |
| G4 | 非模态 | 关于页打开状态下，点主窗直接输入 | 主窗可正常输入，无需先关关于页 | ◐ 非阻塞成立（关于页开着时菜单命令、消息循环、窗口枚举全部正常，进程不卡死）；「直接输入」脚本判据留白：WM_CHAR/keybd_event 均未产生 dirty 标记（WebView 输入不走窗口级字符消息），需真键盘人工补验一次 |
| G5 | 断网负例 | 关进程：`.\16_g_launch.ps1 -Target portable -Update dead -ResetCheckState`；开关于页（显示未检查）→ 点「检查更新…」 | 数秒内关于页变失败态（含错误摘要）、应用无卡死；`.\17_g_probe.ps1` 窗口枚举正常返回 | ☑ 检查完成后首次开页显示「更新状态=检查失败：网络请求失败」+「最近检查=时间戳」（g5d.log），进程存活、无卡死。注意：自动检查有 ~10s 启动延迟 + 信封→旧清单两段回退，**开页必须等检查落定**，否则复用分支不重载（见问题记录 harness 注记） |
| G6 | 旧壳回归 | `.\16_g_launch.ps1 -Target legacy`；旧壳「文件→关于 Mote…」；`.\17_g_probe.ps1` | 探针 `LEGACY_ABOUT_COUNT>=1`（class `MoteAboutDialog`）——仍走手写对话框、可正常打开关闭 | ☑ 手写对话框全绿（g6f.log/g6h.log）：标题「关于 Mote」、正文「版本 1.0.41 (901)」+ 版权 + SysLink + 「检查更新…」「关闭」按钮。**但触发只能走真键盘 Alt+F→A**：WM_COMMAND 40007 Post/Send 均无效、且 EnumWindows 枚举不到该 WS_POPUP owned 窗（探针判据恒 0，需 FindWindowExW——见问题记录 harness 注记） |
| G7 | 自动化回归 | 02_build 已含：`ctest -R "^(mote_core_tests\|win_encoding_tests\|update_fenestra_tests)$"`；CI windows-fenestra | 三项单测绿 + CI run 47277169406 全绿（已达成，随翻正文档记录） | ☑ |

## 收尾

- 全部绿后：把结果矩阵回写本页 + 设计页 §6 状态，并按 §7 口径同步清单执行 README/技术方案「关于页」行翻正（随发布提交）。
- 残项处理：任何一项不过 → 在本页「问题记录」节追加脚本输出与截图说明，不直接改代码（遵循先定口径再动码）。

## 问题记录

- 2026-12-04 探针采样（legacy 误启现场，行为观测归框架有效）：同进程两扇「关于 Mote」并存 + 标称 560×680 实测 459×679（宽高比不一致）。已立 fenestra LinYuwei82/fenestra#18。G1a/G3 执行时按该 issue 结论复核，暂不阻塞其余项。
- 2026-12-05 G 组执行（pin a2aec74 + mote ac0cb95，构建 901，serve 902 签名清单）：
  - **G-A（fenestra，框架级）**：关于窗标题栏显示「Mote」而非「关于 Mote」。根因链：`shell/fenestra_win/main.cpp:91 config.accessibility.name="Mote"` → fenestra `add_window` 对**每个**新窗调 `apply_accessibility(config_.accessibility, index)`（runtime.cpp:290）→ `set_accessible_name` 在 win32 用 `SetWindowTextW` 把可访问名**直接写进标题栏**（win32_window.h:116/127）→ 关于窗创建时的专窗标题被全局应用名覆盖且无人恢复（主窗因 shell `updateTitle()` 后写而幸存，属 last-writer-wins 巧合）。现场证据：title_probe.log（THICK=False 正常、手动 SetWindowText 后 4s 不回写=一次性覆盖，非周期同步）。show_about_window 传参本身正确（runtime_about.cpp:103-108）。
  - **G-B（fenestra，框架级，比 #18 更重）**：关闭关于窗 → 2s 内整进程退出（主窗同亡，无 WER 记录）。根因：win32_window.h `WM_DESTROY` 分支**无条件** `PostQuitMessage(0)`（a2aec74 行 252，blame cb644bbd 2026-12-01）——任一顶层窗销毁即终止 UI 消息循环。多主窗场景同受影响。现场证据：g3b2.log（关窗 T+2s PROC=False）；旧脏实例复现同症状。
  - **G-C（mote，产品缺口）**：关于页「检查更新…」点击后不就地刷新。检查本身成功（注册表 LastUpdateCheck 更新、诊断文本再渲染即为新态），但 `main.cpp:128-129` finished hook 只调 `about().set_update_status(snapshot)`，**未随后调 `runtime.refresh_about_window()`**——框架契约（runtime.h:206-207「动作回调写回新状态后调用；关于页未打开返回 false」）要求由应用补这一下。设计页 §行73 的口径同样遗漏，翻正时需一并改。**注意**：#B 修复前「关页重开」不能作为 G2 的绕行验收路径（关页即进程亡）。
  - **harness 注记（17_g_probe / 触发脚本待修，先记后改）**：① `FRAMEWORK_ABOUT_COUNT` 以标题全等「关于 Mote」判定，被 G-A 骗为 0——判据应改为 `class=FenestraWindow 且宽 576（或 UIA 内容指纹）`，G-A 修复后再收紧；② 探针报过 thick=True 系误读（同进程主窗 1196 宽混采），现场直测 about 窗 style=0x14CA0000 THICK=False；③ G6 的 `LEGACY_ABOUT_COUNT` 用 EnumWindows 恒 0——旧壳关于窗是 **WS_POPUP owned 窗，EnumWindows 不枚举**，须 `FindWindowExW(NULL,NULL,'MoteAboutDialog',NULL)`；④ 旧壳 WM_COMMAND 40007 Post/Send 均不触发（原生菜单项只认菜单通道），触发用 SetForegroundWindow + SendKeys `%{f}`→`a`（实测有效）；⑤ 自动检查有 ~10s 启动延迟且信封失败后走两段回退，G5 类断言必须等检查落定（注册表时间戳）后**首次**开页，早开页 + 复用分支不重载会假红。
  - 证据留档：`/tmp/mote-g-evidence-20261205/`（uia_dump2/g1b/g2_full/g3b2/g4b/g5d/g6f/g6h/title_probe/diag 等 15 件，2026-12-05 13:42 拉取）。
