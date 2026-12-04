# 设计：Windows 默认发布链 joint-flip（legacy → fenestra）

> 状态：**已实施**（2026-12-04，代码 `79ec891`；A/B/C 决策经用户批准：pin 维持 `05962bdf`、
> `FENESTRA_REF.txt` 单来源、首版 `1.0.41+38`。发布机本地复验三项全过；CI dry-run 双向验证
> 待推送后执行）。
> 来源：Windows Fenestra 实机验收矩阵 A–F 全绿（[实机验收记录](实机验收-Windows-Fenestra-2026-12-04.md)）的遗留第一项。

## 1. 背景（验收事实）

线上 Windows 默认发布仍是旧壳。验收与门禁已就绪，但「默认翻转」由**多处互相咬合的开关**构成，
`release-windows.yml` 头注与 `docs/发布工作流.md` 均已写明必须**联动同笔**执行：

| 接入点 | 现状 | 翻转后 |
|---|---|---|
| `release-windows.yml` 构建步骤 | `cmake -S native --preset windows-release ... -DMOTE_RELEASE_BUILD=ON`（旧壳目标 `Mote.exe`，无 Fenestra 检出） | 增加 Fenestra 检出 + `-DMOTE_FENESTRA_SHELL=ON -DMOTE_FENESTRA_ROOT=...`（目标 `MoteFenestraWin.exe`） |
| `release-windows.yml` 发布步骤 | `publish_windows.ps1 ...`（不传 `-WinUpdate`，吃默认 `legacy`） | 显式传 `-WinUpdate ${{ inputs.shell }}` |
| `publish_windows.ps1:48` | `$WinUpdate = "legacy"` 默认 | 默认 `fenestra` |
| `publish_windows.sh:49` | `WIN_UPDATE_MODE="${WIN_UPDATE_MODE:-legacy}"` | 默认 `fenestra` |
| `package_windows.ps1:15` | `$SourceExe = "Mote.exe"`，Fenestra 构建需手传 `-SourceExe MoteFenestraWin.exe` | 未显式传参时按 `CMakeCache` 壳形态自动取源 exe（与 zip 尺寸上限同源） |
| guard | `--win-update fenestra` 门禁已落地（WebView2Loader.dll 同层），默认 `legacy` | **不改**（guard 默认保守无害，publish 侧改为始终显式传值） |

只翻其中任何一处都会静默错配：yml 构建 Fenestra 而 publish 按 legacy 校验（zip 尺寸已按缓存自适应，
`MoteFenestraWin.exe` 若没改名会以错误形态进清单）；反之翻脚本默认而 yml 仍产旧壳，
`check_win_fenestra` 只查 loader 同层——旧壳 zip 也带 `WebView2Loader.dll`，**该门禁分不出壳形态**。
所以本设计同时补一条形态一致性断言（§3.3），把错配从「静默」变成「红」。

不需要动的：`build_installer.ps1`（吃 `dist\Mote-Windows\Mote.exe`，打包脚本已把 Fenestra 产物落成同名，
ProgID/OpenWithProgids 复用不变）；`check_win_fenestra` 本身；manifest schema；macOS 链路。

## 2. 方案对比

1. **默认翻转 + yml input 保留回退通道（推荐）**：脚本默认翻 `fenestra`；`release-windows.yml`
   新增 `workflow_dispatch` input `shell`（`fenestra|legacy`，默认 `fenestra`；tag 事件恒为
   `fenestra`）。回退 = 一次 dispatch 选 `legacy`，或 revert 该笔代码 commit。
2. 只做 yml input、脚本默认不动：本地手跑发布链仍默认旧壳，「默认翻转」名实不符，忘传参数即回旧态。
3. 删除 legacy 通道：回滚要改代码，且旧壳回归网（ci.yml windows job）与发布通道脱钩，不建议。

## 3. 改动清单（批准后实施）

### 3.1 代码（一笔 commit）

- `.github/workflows/release-windows.yml`：
  - 新增 step：从单来源文件读 pin → `actions/checkout` `LinYuwei82/fenestra`（公开仓，只读）到
    `extern/fenestra`，`ref` 用该 env（镜像 ci.yml windows-fenestra job 的写法）；
  - 构建步骤：`shell` input 为 `fenestra` 时追加
    `-DMOTE_FENESTRA_SHELL=ON "-DMOTE_FENESTRA_ROOT=$GITHUB_WORKSPACE/extern/fenestra"`；
  - 新增 input `shell`（choice `[fenestra, legacy]`，默认 `fenestra`；tag 触发无 input，恒定
    `fenestra`）；发布步骤改传 `-WinUpdate "$shell"`（tag 时 `$shell='fenestra'`）；
  - 头注「切换发布链时……联动翻转」段落改为「已于本 commit 翻转，legacy 通道仅作回退」。
- `.github/workflows/ci.yml`：windows-fenestra job 的 `FENESTRA_REF` env 改读同一单来源文件
  （消除双处手工维护），bump 语义注释随文件迁移。
- 新增 `tools/release/FENESTRA_REF.txt`：内容 `05962bdf41c9145282e607843c25a76a42ee24d3` + 一行来源注释。
- `tools/package/package_windows.ps1`：把 `CMakeCache` 壳形态判定提前到取 exe 之前；
  `-SourceExe` 未显式传且形态为 fenestra → `MoteFenestraWin.exe`（显式传参仍以参数为准）。
- `tools/release/publish_windows.ps1`：`-WinUpdate` 默认 `fenestra`；guard 参数改为**始终显式**传
  `--win-update $WinUpdate`（现在只在非 legacy 时传）；新增一致性断言（§3.3）。
- `tools/release/publish_windows.sh`：`WIN_UPDATE_MODE` 默认 `fenestra`；同一断言。

### 3.2 决策点（批准时一并裁决，已给推荐值）

- **A. 发布 pin 取值**：推荐 `05962bdf`（验收矩阵 A–F 就是在该 pin 上跑绿的，翻转发的是验过的那份）；
  `a2aec74`（ctest 门控，不改壳行为）留给常规 bump PR 单独验证，不与 flip 混笔。
- **B. pin 单一事实来源**：推荐新增 `tools/release/FENESTRA_REF.txt`（两 workflow 共读）；
  备选是保留双处 + 加「两个 yml 的 pin 必须相等」的 CI 断言步骤——文件方案更简单且不易漏。
- **C. 首个 Fenestra 正式版版本**：推荐 `1.0.41 + BUILD.txt 38`（tag `mote-v1.0.41+38`）；
  测试标签 1.0.41+901/902 未上线，`check_version_bump.py` 对照线上（1.0.40+37）无冲突。
  flip commit 本身不动 VERSION.txt/BUILD.txt。

### 3.3 一致性断言（新增逻辑，进 publish 两个脚本）

publish 从 `$BuildDir/windows/CMakeCache.txt` 读 `MOTE_FENESTRA_SHELL:BOOL`，与 `-WinUpdate`/
`WIN_UPDATE_MODE` 冲突（ON↔legacy 或 OFF↔fenestra 且缓存存在）→ 直接 Fail，文案含两侧实际值；
缓存缺失沿用现状（fenestra 模式由 guard 的 loader 门禁兜底）。至此壳形态在三处
（zip 尺寸上限、SourceExe、guard 参数）全部以构建缓存对齐发布意图。

### 3.4 文档同步（另一笔 commit，code/docs 分笔）

- `docs/发布工作流.md` §99–102 blockquote：默认口径改为 fenestra，注明回退通道；
- `docs/DECISIONS.md`：记 flip 执行（时间、commit、pin、决策点 A/B/C 结论）；
- `docs/实机验收-Windows-Fenestra-2026-12-04.md` 遗留段：划掉「默认翻转待执行」；
- 本文件状态改「已实施」并附 commit 号。

## 4. 验证口径

- **本地（发布机）**：现有 fenestra `build/windows` 缓存上重跑
  `package_windows.ps1 -SkipBuild`（不带 `-SourceExe`）应自动取 `MoteFenestraWin.exe` 且
  `publish_windows.ps1 -SkipUpload` 全绿；负样本：fenestra 缓存 + `-WinUpdate legacy` → 断言必红。
- **CI（GitHub，dry-run 不碰线上）**：
  `workflow_dispatch` `dry_run=true` × {`shell=fenestra`, `shell=legacy`} 各一次，两条链全绿且
  产物 zip 内 exe SHA256 与对应构建目录一致、legacy 包 zip 尺寸按 2 MB 口径；
- **ci.yml**：FENESTRA_REF 改读文件后 windows job 与 windows-fenestra job 各全绿一次；
- **回滚演练**（口径而非动作）：确认 `shell=legacy` dispatch 即完整旧链，无需 revert。

## 5. 非目标

- 不上传 OSS、不改线上清单、不建 Release（首条正式 fenestra 发布另起执行，走 tag）；
- 不做体积优化；不改 manifest schema 与客户端判定；
- 不动 macOS 发布链（其 fenestra 口径已另行落地）;
- 发布机善后（测试标签 1.0.41+901 客户端、`MoteAcceptServe` 计划任务、serve/portable 目录）另单处理。
