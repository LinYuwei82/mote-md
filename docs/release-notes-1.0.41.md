## Mote 1.0.41

### 说明

本次为 Windows 版本（macOS 端暂维持 1.0.40，随后跟进）：Windows 默认发布链首次切换到新的 Fenestra 外壳。产物仍以 `Mote.exe` 打包，ProgID 与文件关联沿用，安装路径与使用习惯不变。

### 更新内容

- **Windows 外壳切换为 Fenestra**：编辑、所见即所得/源码切换、拖拽（`.md` 打开 / PNG 插入）、最近文件、系统深色模式跟随、PDF 导出（复用旧壳 A4 分页版式）等能力与 1.0.40 对齐，实机验收矩阵（升级、回退、验签负例等 A–F 全组）通过。
- **应用内自动升级生效（本版本起）**：Fenestra 壳支持两条升级路径——安装版「检查更新 → 立即更新」静默安装新包并自动重启；免安装绿色版 zip 原生自替换（成功后清理下载与解压残留，无 `.old` 目录遗留）。
- **清单签名信封校验**：更新检查优先校验独立签名信封 `manifest.sig`（Ed25519），被篡改的清单会被拒绝并提示「更新清单验签失败」；信封缺失时自动回退校验清单内嵌签名，旧客户端不受影响。
- **`.md` 关联行为不变**：仍只登记 ProgID `Mote.md` 与 `OpenWithProgids`，不抢占系统默认程序；已设置的默认关联保持有效。

### 下载

| 平台 | 文件 | 说明 |
| --- | --- | --- |
| Windows | `mote-1.0.41-win64-setup.exe` | 安装版（Fenestra 壳） |
| Windows | `mote-1.0.41-win64-portable.zip` | 免安装绿色版（Fenestra 壳） |
| macOS (Apple Silicon) | `mote-1.0.40-macos-arm64.dmg` | 本版本 macOS 不更新 |

### 更新策略

本次为普通更新，非强制；灰度 100%。

### 升级与迁移

- 当前 1.0.40 及更早 Windows 旧壳用户：可在应用内「帮助 → 检查更新」获取 1.0.41 并下载安装（旧壳仅支持整包安装器升级），也可到官网手动下载；覆盖安装即完成外壳切换，文档与配置无需迁移。
- 升级到 1.0.41 后，后续 Windows 更新走应用内自动升级，无需再手动下载。

### 校验

各安装包的 SHA256 与大小以线上更新清单为准：

```bash
curl -s https://dl.xiaotu.online/mote/updates/stable/manifest.json
```

对应字段为 `platforms.windows.artifacts.portable` 与 `platforms.windows.artifacts.setup`；清单本身可用 `manifest.sig` 信封离线验签（公钥内置于应用）。
