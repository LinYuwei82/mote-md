## Mote 1.0.34

### 改进

- **启动进入空白文档**：打开应用或新建窗口时不再自动载入内置《Mote · 使用说明》，直接进入未命名的空白文档；示例文件仍随安装包保留，可通过「文件 → 打开」查看。

### 下载

| 平台 | 文件 | 说明 |
| --- | --- | --- |
| macOS（Apple Silicon） | `mote-1.0.34-macos-arm64.dmg` | 拖拽到「应用程序」即可 |
| Windows | `mote-1.0.34-win64-setup.exe` | 安装版 |
| Windows | `mote-1.0.34-win64-portable.zip` | 免安装绿色版 |

### 校验

随附 `SHA256SUMS.txt`，下载后可自行校验：

```bash
# macOS / Linux
shasum -a 256 -c SHA256SUMS.txt

# Windows（PowerShell）
Get-FileHash SHA256SUMS.txt -Algorithm SHA256
```
