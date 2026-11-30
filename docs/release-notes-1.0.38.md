## Mote 1.0.38

### 说明

本次为 macOS 交互修复版本：修复在「另存为」等系统文件对话框里无法用 `Command + V` 粘贴文件名的问题。不改变文档内容、格式与保存结果，Windows 端行为不变，两端同步发布同版本。

### 更新内容

- **保存对话框支持粘贴文件名**：剪切/复制/粘贴/全选四个编辑菜单项改回 AppKit 标准响应链分发。系统保存面板由 `openAndSavePanelService` 独立进程承载，原先固定在自定义 target 上的转发到不了面板的文件名输入框，菜单里的标准编辑命令因此全部落空。
- **同一修复覆盖复制与全选**：保存对话框中 `Command + C`、`Command + A` 也一并恢复正常。
- **编辑器行为不变**：正文内的快捷键仍由键盘监视器优先处理；跨块选区的复制/剪切继续由页面算内容、外壳写剪贴板，菜单点击路径也保持原样。

### 下载

| 平台 | 文件 | 说明 |
| --- | --- | --- |
| macOS (Apple Silicon) | `mote-1.0.38-macos-arm64.dmg` | 已签名并公证 |
| Windows | `mote-1.0.38-win64-setup.exe` | 安装版 |
| Windows | `mote-1.0.38-win64-portable.zip` | 免安装绿色版 |

### 校验

SHA256：

```text
mote-1.0.38-macos-arm64.dmg
7c06812c5e3ed2c30c212922fd08e19f3f37a76c816aaa2ec059ceb84b6b13fe

mote-1.0.38-win64-portable.zip
668267e548e7f588a95f28937f57773dec7d90ca6dc234ea0fd5a66fbd5440af

mote-1.0.38-win64-setup.exe
51138af8166b0bf63e3edef591bb8d6d38e3bd6fd04ac035111d8ee7fbcc96f8
```

macOS / Linux 校验：

```bash
shasum -a 256 mote-1.0.38-macos-arm64.dmg
```

Windows（PowerShell）校验：

```powershell
Get-FileHash .\mote-1.0.38-win64-portable.zip -Algorithm SHA256
Get-FileHash .\mote-1.0.38-win64-setup.exe -Algorithm SHA256
```

### 更新策略

本次为普通更新，非强制；灰度 100%。
