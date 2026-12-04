# 实机验收：Windows 关于页接入框架 AboutOptions（G 组）

- 状态：**待执行**（脚本已备，判据来自设计页 §6）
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
| G1a | 框架关于页内容（绿色版） | `.\16_g_launch.ps1 -Target portable -Update local -ResetCheckState`；手动「文件→关于 Mote…」；`.\17_g_probe.ps1` | 探针 `FRAMEWORK_ABOUT_COUNT=1`、THICK=False（尺寸记实测，目标机 DPI 缩放下 GetWindowRect 会虚拟化，560x680 只作参考不作硬断言）；肉眼核对：版本 1.0.41 / 构建 901、框架版本非空、版权、更新通道 stable、安装形态=「绿色版（解压覆盖）」、官网与下载链接可点 | ☐ |
| G1b | 安装形态文案（安装版） | `.\16_g_launch.ps1 -Target installed -Update local -ResetCheckState`；开关于页 | 安装形态=「安装版（静默升级）」，其余同 G1a | ☐ |
| G2 | 状态桥（不重开窗） | 承 G1a：关于页初始显示未检查；点关于页内「检查更新…」 | 等待数秒后关于页就地刷新为「有新版本 1.0.42」（serve 上 902 清单）；无需重开关于页 | ☐ |
| G3 | 复用 + 不扰 dirty | 主窗输入若干字符不保存（标题现未保存标记）；关关于页再重开两次；`.\17_g_probe.ps1` | 关于窗始终 1 个（计数不因重开增加）、聚焦回该窗；关关于页后主窗未保存标记仍在、内容未丢 | ☐ |
| G4 | 非模态 | 关于页打开状态下，点主窗直接输入 | 主窗可正常输入，无需先关关于页 | ☐ |
| G5 | 断网负例 | 关进程：`.\16_g_launch.ps1 -Target portable -Update dead -ResetCheckState`；开关于页（显示未检查）→ 点「检查更新…」 | 数秒内关于页变失败态（含错误摘要）、应用无卡死；`.\17_g_probe.ps1` 窗口枚举正常返回 | ☐ |
| G6 | 旧壳回归 | `.\16_g_launch.ps1 -Target legacy`；旧壳「文件→关于 Mote…」；`.\17_g_probe.ps1` | 探针 `LEGACY_ABOUT_COUNT>=1`（class `MoteAboutDialog`）——仍走手写对话框、可正常打开关闭 | ☐ |
| G7 | 自动化回归 | 02_build 已含：`ctest -R "^(mote_core_tests\|win_encoding_tests\|update_fenestra_tests)$"`；CI windows-fenestra | 三项单测绿 + CI run 47277169406 全绿（已达成，随翻正文档记录） | ☑ |

## 收尾

- 全部绿后：把结果矩阵回写本页 + 设计页 §6 状态，并按 §7 口径同步清单执行 README/技术方案「关于页」行翻正（随发布提交）。
- 残项处理：任何一项不过 → 在本页「问题记录」节追加脚本输出与截图说明，不直接改代码（遵循先定口径再动码）。

## 问题记录

- 2026-12-04 探针采样（legacy 误启现场，行为观测归框架有效）：同进程两扇「关于 Mote」并存 + 标称 560×680 实测 459×679（宽高比不一致）。已立 fenestra LinYuwei82/fenestra#18。G1a/G3 执行时按该 issue 结论复核，暂不阻塞其余项。
