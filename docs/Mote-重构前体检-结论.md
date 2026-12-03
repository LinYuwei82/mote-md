# Mote 重构前体检结论（Fenestra 换壳方案 · 第 7 节）

> **基线说明（2026-12-03 补记）**
> - 基线提交：`9bc20b6`（`main`），版本 `1.0.40` / build `37`；体检日期：2026-12-02。
> - 覆盖范围：旧壳 `build/release` 重建与 ctest 2/2、与 Fenestra 的重复代码行数、IPC 适配与 PDF/剪贴板/拖放对等缺口评估、CI 红项归因、线上清单校验。
> - **基线已落后：截至补记时 `refactor/fenestra-shell` 已比该基线多 23 个提交（HEAD `2bc8867`），Fenestra 壳、update-fenestra 与发布链均有改动；本文的重复代码行数与估时需重跑，不能直接作为当前决策依据。**

- 仓库：`/Users/lin/Projects/mote`，`main` @ `9bc20b6`，版本 `1.0.40` / build `37`
- 体检日期：2026-12-02（macOS 15.8，Apple Silicon）
- 口径：先重建 `build/release`，再跑 ctest、MOTE_PERF 与线上清单校验

## 0. 结论先行

| 项目 | 结果 |
| --- | --- |
| ctest | **2/2 通过**（core 590 断言 + win_encoding），本地无红 |
| 与 Fenestra 重复代码 | **约 1,900 行**（1,700–2,100，约占两端 shell 9,600 行的 20%） |
| IPC 适配层 | 纯适配 3–4 天；**保持 PDF/剪贴板/拖放对等需 6–8 天（点估 ~6.5 天）** |
| 判断 | **落在「超过 5 天」一侧 → 先回 Fenestra 补 IPC/平台能力，再进 Step 1** |

> 前置纠偏：本机没有复现「macOS crash」。Mote CI 没有 macOS job；Fenestra 的 macOS job 失败是 runner 容量取消（`job was not acquired by Runner`），不是应用崩溃。Mote 历史上真实的关窗崩溃是 1.0.29 的 `releasedWhenClosed` 双释放，1.0.30 已修复（`docs/DECISIONS.md` 第 6 条），不属于当前红项。

## 1. 构建与 ctest

重建命令：`cmake -S native --preset macos-release && cmake --build build/release`（45/45 成功）。

```
1/2 Test #1: mote_core_tests ........ Passed 0.29 sec
2/2 Test #2: win_encoding_tests ..... Passed 0.25 sec
100% tests passed, 0 tests failed out of 2
```

**core 21 个用例**（`native/tests/core_tests.cpp`，590 项断言）：
`testJson, testUpdate, testUpdateEngine, testVerifySignature, testBase64, testPaths, testTextEncoding, testImageStore, testPendingMarkdown, testChangeBaseDirReloads, testMessageDispatch, testDirtyTracking, testClipboardCommands, testInjectDocumentHook, testClipboardImagePaste, testChunkSplitting, testBlockLayout, testImageMessages, testPdfPending, testCommandTable, testRecentFiles`

**win_encoding 7 个用例**（`native/tests/win_encoding_tests.cpp`）：
`test_valid_utf8, test_roundtrip, test_decode_strict_or_acp, test_paths, test_system_error_text, test_write_stdout_redirect, test_gbk_file_pipeline`

### 已知红项（CI）

| 红项 | 事实 | 原因 / 影响 |
| --- | --- | --- |
| Mote CI `CI`（main，run `46902799722`） | `guard / manifest_v2 selftest` 失败，后续步骤未执行 | `test_release_tag.py:85` 断言临时仓库的 `BUILD.txt` 路径，实际输出是 Windows 8.3 短路径 `RUNNER~1`，期望是 `runneradmin`。是测试路径口径问题，不是构建/单测失败 |
| 「macOS crash」 | 未复现 | Mote CI 无 macOS job；本机构建后启动冒烟正常（`ready` / `nav_finish` / `first_paint` 均有输出）。Fenestra macOS job 的失败是 runner 容量取消，不是崩溃 |
| 「quality 失败」 | Fenestra CI `quality` 红 | `clang-format --dry-run --Werror` 在 `src/kernel/app.cpp:23-24` 报格式违规（run `46910214382`） |
| 附：Fenestra Windows 单测 | run `46907807510` 中 `fs_commands` 2 处失败 | `fs_commands_test.cpp:90/136`：读取内容 JSON 断言与路径越界 `Forbidden` 断言；与 Mote 无关，但换壳后共用 Fenestra 测试面时需关注 |

## 2. 与 Fenestra 重复的代码行数（估算）

口径：按能力归属文件计数；混合文件按功能段折算；**「重复」只算 Fenestra 已有等价 API 的行**，Mote 业务逻辑、PDF/HTML 导出、关于面板、安装器 UI 不计入。两端 shell 合计 9,600 行（mac 3,827 / win 5,773）。

| 能力 | mac 相关行 | win 相关行 | 能力合计 | mac 可删 | win 可删 | 重复合计 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 窗口 | ~570 | ~1,160 | ~1,730 | ~200 | ~240 | **~440** |
| 菜单 | ~390 | ~480 | ~870 | ~280 | ~260 | **~540** |
| 对话框 | ~255 | ~440 | ~695 | ~70 | ~190 | **~260** |
| 剪贴板 | ~45 | ~490 | ~535 | ~15 | ~40 | **~55** |
| 拖放 | ~165 | ~320 | ~485 | ~10 | ~10 | **~20** |
| 更新下载 | ~357 | ~1,033 | ~1,390 | ~80 | ~500 | **~580** |
| 合计 | ~1,780 | ~3,920 | **~5,700** | **~655** | **~1,240** | **~1,900** |

关键依据：
- 窗口：mac `main.mm` 的 AppDelegate/多窗口注册表/菜单安装约 150 行、`main_window_core.inc` 窗口创建约 22 行；win `main.cpp` 单实例与窗口循环、`main_window_window.inc` 的类注册/创建/`window_proc` 约 270 行。
- 菜单：mac `menus.mm` 240 行中约 200 行是快捷键解析与菜单构建；win `menus.cpp` 283 行中约 240 行同构。
- 对话框：仅文件打开/保存面板算重复（mac `dialogs.mm`、win `dialogs.cpp`）；关于面板与未保存确认框 Fenestra 没有对应能力。
- 剪贴板：Fenestra 只有 `clipboard_set_text/get_text`；HTML 与图片链路不算重复。
- 拖放：Fenestra 只有 `set_file_drop_enabled`，没有路径回调；重复仅注册/开关。
- 更新下载：Fenestra `updater` 已有 check/download（WinHTTP / NSURLSession / libcurl）；Mote 的 Sparkle 安装、Inno/绿色包落地、更新 UI 不算重复。

**Fenestra 缺口（不重复、需要补或移植）约 2,600 行**：HTML/图片剪贴板（win 的 DIB→PNG 约 117 行）、拖放路径回调（win `drop_target.cpp` 253 行）、PDF 落盘与返回值 eval（mac PDF 导出 ~400 行）、更新安装/Sparkle/安装包 UI（~760 行）、标准编辑菜单 selector（保存面板 Cmd+V）、关于/提示对话框（~415 行）。

## 3. core/editor_controller 消息类型（IPC 适配面）

页面 → 原生共 **16 种**（`core/editor_controller_message.inc`）：
`ready, view, dirty, stats, save, open, drop, image, crossSelection, editCommand, clipboardWrite, openLink, export, status, error, log`

原生 → 页面共 **20 个 JS 入口**（`core/js_bridge.h`）：
`setMarkdown, newDocument, requestSnapshot, markSaved, undo, redo, clipboardCopy, clipboardPaste, toggleToc, toggleSource, zoomBy, resetZoom, setTheme, format, exportHtml, insertImage, applyBaseHref, clearBaseHref, enableStatusBar, statusMessage`

另有 3 条注入通道（单脚本 / `PostWebMessageAsJson`（仅 win）/ UTF-8 分片）和这些状态耦合：
- 页面代次 `pageGeneration`：用 URL fragment `g<n>` 丢弃旧页迟到消息；
- `ready` 前缓存正文、`<base>`、主题；`ready` 后补发；
- 脏标记、跨块选区、待导出 PDF 路径；
- 多窗口按 keyWindow / `GWLP_USERDATA` 路由；
- 大文档 512 KB 脚本预算与分片注入。

## 4. 包体积与启动耗时基线

| 产物 | 字节数 | 备注 |
| --- | ---: | --- |
| macOS DMG（带 Sparkle） | **3,219,950** | 与线上清单一致；本地 `.app` 8,564 KB，主二进制 562,488 B，Sparkle 3,020 KB |
| Windows 绿色包 | **1,881,457** | 线上 `portable` |
| Windows 安装包 | **3,564,712** | 线上 `setup` |

**macOS MOTE_PERF 实测（本机、热态、n=1，单位 ms）**：

| 场景 | 窗口可见 | 页面 ready | nav_finish | 首帧（epoch 差） |
| --- | ---: | ---: | ---: | ---: |
| 空白 | 184.8 | 311.2 | 316.1 | 326 |
| welcome.md（44 块） | 162.7 | 318.6 | 368.2 | 386 |
| README.md（57 块 / 5,156 CJK） | 198.8 | 346.0 | 350.0 | 450 |

README 关键分段：`did_finish_launch` 110.4 → `file_read_done` 170.8 → `page_written` 183.0 → `navigate` 186.1 → `window_shown` 198.8 → `nav_commit` 318.4（+119.6）→ `ready` 346.0 → `nav_finish` 350.0；前端 `first_paint` 距页面 boot 136 ms。

**Windows 基线（文档实测，非本次运行）**：1.0.37 中位数热启动 **297 ms** / 冷启动 **475 ms**；1.0.36 分段显示 WebView2 控制器 194/330 ms、导航 84/69 ms 是主要成本。当前 1.0.40 未重测，1.0.37 后该链路无行为改动。

## 5. 线上 manifest.json

`https://dl.xiaotu.online/mote/updates/stable/manifest.json`（HTTP 200，1,391 B）：

- 版本：**1.0.40**，build **37**，`min_os` 14.0，`rollout_percent` 100，`channel` stable，`updated_at` 2026-12-01T16:42:53Z
- 清单签名：Ed25519，64 字节，**验签通过**
- 清单公钥（trust anchor）：`9775c126ac2355c0c6b82089560c9428686bc496323f8b0a80a1d4caed610a72`
- 公钥 SHA-256 指纹：`7b6e5244a303431f2942bc373792a0646721e375b7646728b4d61f73990b1298`
- `key_id`：`2026-11`
- Sparkle 公钥（`SUPublicEDKey`，另一把独立密钥）：`HgCDvW0MQ32HFguQ/jW5fVtQh74lBsXMsyfo0sRLH1Y=`，SHA-256 指纹 `e5bccdcc106900119805616a6ad65175d9e0c72c0a65a06b6eb3771721196bcf`

## 6. IPC 适配层工作量与判断

| 工作项 | 估时 |
| --- | ---: |
| 16 种页面消息 → Fenestra command（建议单条 `mote.pageMessage` 多路复用）+ 窗口路由 | 1.0 天 |
| 页面 shim：`webkit.messageHandlers.mote` / `chrome.webview` → `__fns.invoke` / `onEvent`，保留 `window.mote` API | 0.5–1.0 天 |
| 20 个原生 → 页面调用走 `eval`；Windows 三条注入通道迁到 `post_text`/`eval`，验证 512 KB 分片 | 0.5–1.0 天 |
| 保持对等所缺的 Fenestra 原语：返回值 eval（PDF 尺寸/内容就绪）、HTML/图片剪贴板、拖放路径回调、PDF 落盘 | 2.5–4.0 天 |
| 多窗口/菜单/对话框/更新联调与双端回归 | 1.0–2.0 天 |
| **合计（完整对等）** | **6–8 天（点估 ~6.5 天）** |

**判断：落在「超过 5 天」一侧。** 如果 Step 1 明确不含 PDF 导出、富文本/图片剪贴板、拖放路径，纯 IPC 适配可以压到 3–4 天；但这些是 Mote 现有验收线内的能力，按完整对等估算必须先把下列能力补进 Fenestra，再开始 Step 1：

1. 可返回结果的 `eval`（或命令化 JS 求值），用于 PDF 尺寸、`pdfContentReady`、快照；
2. HTML 与图片剪贴板读写；
3. 文件拖放的路径回调（现在只有 `set_file_drop_enabled`）；
4. PDF 落盘/打印参数（A4、页边距、无页眉页脚）；
5. 标准编辑菜单 selector（否则保存面板里 Cmd+V 粘贴文件名会退化）。
