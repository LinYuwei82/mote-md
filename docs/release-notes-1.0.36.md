## Mote 1.0.36

### 说明

本次为 Windows 端重新构建发布，功能与 1.0.35 一致；版本号更新用于区分重打包产物。macOS 最新版本仍为 1.0.35。

### 更新内容

- Windows 安装版与绿色版重新构建并发布。
- 无功能变化；已有文档、配置与数据不受影响。

### 下载

| 平台 | 文件 | 说明 |
| --- | --- | --- |
| Windows | `mote-1.0.36-win64-setup.exe` | 安装版 |
| Windows | `mote-1.0.36-win64-portable.zip` | 免安装绿色版 |

### 校验

SHA256：

```text
mote-1.0.36-win64-portable.zip
182de670a2db983e4e779fbe9d8514216ffe9173a19d337d3ae0ffde124efab3

mote-1.0.36-win64-setup.exe
b2078a8d78dabead43a9b37c4acc8407c526a33400deabbfe7d29ee60ffdcb97
```

Windows（PowerShell）校验：

```powershell
Get-FileHash .\mote-1.0.36-win64-portable.zip -Algorithm SHA256
Get-FileHash .\mote-1.0.36-win64-setup.exe -Algorithm SHA256
```

### 更新策略

本次为普通更新，非强制；灰度 100%。
