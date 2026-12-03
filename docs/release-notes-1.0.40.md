## Mote 1.0.40

### 说明

本次为 Windows 版本：改正 Markdown（`.md`）文件的关联注册方式，并在首次启动时给出一次默认程序引导。macOS 端同步发布同版本。

### 更新内容

- **安装器只登记 ProgID 与 `OpenWithProgids`**：安装时写入 ProgID `Mote.md`（打开命令 `"Mote.exe" "%1"`），并把它登记到 `.md` 的 `OpenWithProgids` 中，让 Mote 出现在「打开方式」列表里；不再尝试静默改写 `UserChoice` / `UserChoiceLatest`。
- **首次启动引导（只弹一次）**：首次启动时（或检测到 `.md` 当前默认程序不是 Mote 时）给出一次提示，点击后打开系统「默认应用」设置页——Windows 11 打开 `ms-settings:defaultapps`，Windows 10 打开「默认应用」控制面板页。引导只展示一次，不会每次启动都弹。
- **默认程序需要用户手动选一次**：受 Windows 默认程序保护机制限制，应用无法静默把自己设为 `.md` 的默认打开方式，需要在系统设置里由用户手动选择一次 Mote。设置完成后，双击 `.md` 会直接进入 Mote，只打开一个带文件的窗口。
- **覆盖安装与卸载清理**：从 1.0.37 / 1.0.39 覆盖升级时，会清理旧版遗留的无效 `UserChoiceLatest` 写入；卸载时一并清除 ProgID 与 `OpenWithProgids` 注册项，不留残留键。
- **Fenestra macOS PDF 导出与旧壳版式一致**：改为复用旧壳的 A4 分页导出，导出前进入打印态并隐藏状态栏，按安全切点分页，表格、代码块和图片不跨页；同一份样张与旧壳 5 页 A4 逐页像素一致。

### 下载

| 平台 | 文件 | 说明 |
| --- | --- | --- |
| macOS (Apple Silicon) | `mote-1.0.40-macos-arm64.dmg` | 已签名并公证 |
| Windows | `mote-1.0.40-win64-setup.exe` | 安装版 |
| Windows | `mote-1.0.40-win64-portable.zip` | 免安装绿色版 |

### 更新策略

本次为普通更新，非强制；灰度 100%。

### 升级与迁移

macOS 端从旧壳迁移到 Fenestra 外壳：已安装 1.0.40 及更早旧壳版本的用户**需要手动下载安装，不会自动升级**。旧壳无法识别 Fenestra 的 zip/签名信封，请手动下载 `mote-1.0.40-macos-arm64.dmg`，退出旧版 Mote 后拖入「应用程序」覆盖安装；首次启动 Fenestra 版之后，后续更新才走应用内原生 zip 更新。

### 校验

SHA256：

```text
mote-1.0.40-macos-arm64.dmg
cfb0d95d52ef2181c4b81ee11425127383d67ceb7d4e8108536044264c62031a

mote-1.0.40-win64-portable.zip
de55ad722252bfd553e5bdf4006f93d931b0908ad6f9edfd1c87526b533e3d07

mote-1.0.40-win64-setup.exe
54eb50b50897d626630ab43faa5e7da62212fcf56373dae68e73137d63d146d7
```

macOS / Linux 校验：

```bash
shasum -a 256 mote-1.0.40-macos-arm64.dmg
```
