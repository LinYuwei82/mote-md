## Mote 1.0.37

### 说明

本次为启动性能优化版本，重点缩短 Windows 端热启动与冷启动时间；不改变产品行为，已有文档、配置与数据不受影响。macOS 同步发布同版本，共享前端改动，行为不变。

### 更新内容

- **字体与 mermaid 改为稳定外部文件**：启动/换页不再把 276 KB 字体 base64 成 369 KB 内联进页面，也不再每次按进程号复制 3.3 MB 的 `mermaid.min.js`；改在临时目录使用带文件大小与修改时间的稳定副本，页面通过绝对 `file://` 地址引用。预览页面体积由约 893 KB 降至约 524 KB。
- **空白文档快路径**：Windows 空白启动时由页面在 boot 阶段直接初始化空文档，去掉前端 `ready` 之后原生再下发一次 `setMarkdown("")` 的脚本往返。
- **启动链路诊断打点**：新增 `MOTE_PERF=1` 时可用的分段耗时日志，默认关闭，不影响正常使用。

### 实测（Windows 11 / i5-12600K / WebView2 158）

同一时段 A/B 中位数：

| 场景 | 1.0.36 | 1.0.37 | 变化 |
| --- | --- | --- | --- |
| 热启动（n=7） | 340 ms | 297 ms | -43 ms（-12.6%） |
| 冷启动（n=11） | 531 ms | 475 ms | -56 ms（-10.5%） |

冷启动受内存清理与后台负载影响，单次波动较大；表中为同一时段中位数。

### 下载

| 平台 | 文件 | 说明 |
| --- | --- | --- |
| macOS (Apple Silicon) | `mote-1.0.37-macos-arm64.dmg` | 已签名并公证 |
| Windows | `mote-1.0.37-win64-setup.exe` | 安装版 |
| Windows | `mote-1.0.37-win64-portable.zip` | 免安装绿色版 |

### 校验

SHA256：

```text
mote-1.0.37-macos-arm64.dmg
eda3e97c3cb7aa1fceacd0e5f47bbe18e6624578c028689156e235247eb5b195

mote-1.0.37-win64-portable.zip
1e1344c11b6ec181db9e1dbf0d7f6ce71787605cf1c2bb31cb7646c755da1d85

mote-1.0.37-win64-setup.exe
fc24d496e18a54781f2a3e524b5dec1f532dc6a73a7c9496d4391aa263526014
```

macOS / Linux 校验：

```bash
shasum -a 256 mote-1.0.37-macos-arm64.dmg
```

Windows（PowerShell）校验：

```powershell
Get-FileHash .\mote-1.0.37-win64-portable.zip -Algorithm SHA256
Get-FileHash .\mote-1.0.37-win64-setup.exe -Algorithm SHA256
```

### 更新策略

本次为普通更新，非强制；灰度 100%。
