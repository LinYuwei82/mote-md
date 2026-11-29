## Mote 1.0.35

### 改进

- **收紧段落间距**：编辑器内块与块之间的间距缩减四分之一，多段文字阅读与连续输入更紧凑；PDF 导出保持原有排版不变。

### 下载

| 平台 | 文件 | 说明 |
| --- | --- | --- |
| macOS（Apple Silicon） | `mote-1.0.35-macos-arm64.dmg` | 拖拽到「应用程序」即可 |
| Windows | `mote-1.0.35-win64-setup.exe` | 安装版 |
| Windows | `mote-1.0.35-win64-portable.zip` | 免安装绿色版 |

### 校验

随附 `SHA256SUMS.txt`，下载后可自行校验：

```bash
# macOS / Linux
shasum -a 256 -c SHA256SUMS.txt

# Windows（PowerShell）
Get-FileHash SHA256SUMS.txt -Algorithm SHA256
```
