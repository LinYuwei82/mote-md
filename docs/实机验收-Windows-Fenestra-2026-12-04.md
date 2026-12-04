# Windows Fenestra 实机验收矩阵（2026-12-04）

状态：**A–F 六组全绿，gap 4（Windows 实机验收）闭环**。验收在发布机（Win11 26300）进行，
全程本地供包（`http://127.0.0.1:8000` 测试清单，真实发布密钥签名），**未触碰线上 OSS /
manifest / Release**。测试标签 `1.0.41+901`（真实 Fenestra 构建）与二次构造标签
`1.0.42+902`（同字节包重标清单，仅用于触发提示与自换路径）。

## 矩阵结果

| 组 | 用例 | 预期 | 实测 |
|---|---|---|---|
| A | 产物门禁：构建 + 打包 + `guard preflight --win-update fenestra --offline` + stamp 断言 | 全绿 | ✓ zip 内 WebView2Loader.dll 与壳 EXE 同层 ✓；EXE 内构建号==901 ✓；内联签名+信封本地复验 ✓。唯一红项（fenestra zip 超 2 MB 目标）已按 [设计-绿色包尺寸上限按壳形态](设计-绿色包尺寸上限按壳形态.md) 结构性修复（`71783de`/`e4d783b`，T1/T2/T3 发布机复验） |
| B | 黄金路径：线上 1.0.40 旧壳客户端 → 本地清单提示 → `setup.exe /VERYSILENT` 升级 → 重启为新壳 | 装后为 Fenestra 壳 1.0.41+901 | ✓ FileVersion 1.0.41；WebView2Loader.dll（165,968 B）同层且在导入表；装后 exe 与 dist exe SHA256 逐字节一致（stamp 901 经 A 组断言传递）；`/RELAUNCH=1` 自动重启成功 |
| C1 | 负样本：服务端 zip/setup 字节篡改（清单按干净字节签名） | 拒装 + 下载残留清零 | ✓ 弹「更新包校验失败（SHA256 不一致），已删除下载内容。」；`%TEMP%\Mote-update` 无新增残留；版本不变 |
| C2 | 负样本：清单明文篡改（签名过期） | 检查阶段即拒 | ✓ 弹「检查更新失败 / 更新清单验签失败，已放弃本次更新检查。」 |
| C3 | 负样本：`manifest.sig` 缺失（服务端删文件） | 内联 v2 验签回退 | ✓ 服务端访问日志实证新壳先 GET manifest.sig（404）→ 回退 GET manifest.json 内联验签成功；旧壳（1.0.40）则从不请求 sig——信封对两代客户端均为可选，发布切换天然兼容期 |
| D | 绿色版 zip 整树自换（仅新壳具备） | 换树+自启+无残留 | ✓ 换后树与 dist 逐文件 SHA256 一致（11/11，无缺失/多余）；树目录 mtime=换树时刻；进程 1 秒后从 portable 路径重启；无 `.old`/暂存残留；下载的 zip 与 extracted 目录成功后已清理 |
| E | 升级后冒烟（安装版新壳，人工逐项） | 全可用 | ✓ WYSIWYG 编辑/源码切换、右键「打开方式→Mote」打开 .md、PDF 导出、拖放（.md 打开 / PNG 插入）、最近文件列出与重开、WebView2 深浅色与缩放渲染稳定 |
| F | 同版本不误报（清单==已装 1.0.41+901） | 提示已最新 | ✓ 弹「已是最新版本」，无更新提示（与 C3 同一次点击完成） |

## 行为发现与注记

- **信封签名双代兼容**：旧壳只认内联 v2 签名；新壳优先验 `manifest.sig` 信封、缺失时优雅
  回退内联——发布链可在任意时刻开始/停止产出信封文件，不产生客户端断裂。
- **成功路径不清理已下载的 setup.exe**（B 组安装完成后 `%TEMP%\Mote-update` 保留原包；
  失败路径均删除）。属已知行为，非缺陷；如需清理另立条目。
- **exe 内构建号校验对 setup.exe 不可裸扫**（Inno 压缩存储致假阴性），以「装后 exe==dist
  exe 哈希」或 guard 同源规则为准。
- 发布机 `.md` 系统默认关联被他软件（Mdpad）占用：安装器按设计只登记 `Mote.md` ProgID
  候选、不抢 `UserChoice`，E 组以「打开方式」判定通过。
- 验收脚本与日志留存于发布机 `C:\Users\Lin\dev\`（01–14 编号脚本、`serve_http.log`、
  各 `*.log`）；测试目录 `C:\Users\Lin\dev\mote-fenestra-acceptance\`。

## 遗留

- ~~发布链默认翻转~~ **已执行（2026-12-04，代码 `79ec891`）**：`WIN_UPDATE_MODE`/`-WinUpdate`
  默认 + `release-windows.yml` 构建目标联动翻转，见
  [设计-joint-flip-windows默认发布链翻转](设计-joint-flip-windows默认发布链翻转.md)。
- 发布机当前安装的是测试标签 `1.0.41+901`；善后（重装线上 1.0.40 / 保留 / 待首个
  Fenestra 正式版覆盖）待定。
