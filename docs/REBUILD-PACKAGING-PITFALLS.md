# Mote 重建手册 · 打包坑点详解

## 15. 打包坑点详解（macOS / Windows）

本节细化第 10 节 G 组（P30–P35）。打包是「代码都对、包一跑就崩」的高发区，建议直接照抄 `tools/package/package_macos.sh`、`tools/package/package_windows.ps1`、`packaging/mote.iss` 的处理顺序。

### 15.1 macOS

**M01 工程放在 iCloud「文稿」等同步目录，签名必失败**
FileProvider 会反复给 `.app` 写 `com.apple.FinderInfo`，`codesign` 报 `resource fork, Finder information, or similar detritus not allowed`。
→ 构建目录固定 `build/release`（每次打包清空重建），zip / DMG 暂存放 `$TMPDIR`（脚本用 `mote-stage` / `mote-dmg`）；签名前 `xattr -cr`，并显式删除 `com.apple.FinderInfo` 与 `com.apple.fileprovider.fpfs#P`。

**M02 标准按钮显示英文**
`macdeployqt` 不部署 Qt 翻译，`QMessageBox` 的「保存 / 不保存 / 取消」来自 `qtbase_zh_CN.qm`。
→ 手动拷到 `Mote.app/Contents/translations/`。注意实测路径是 `Contents/translations`，**不是** `Contents/Resources/translations`；缺文件应直接让脚本失败，不要静默出包。

**M03 包体莫名其妙变大，还带进 QML/PDF 依赖**
`macdeployqt` 会把 `QtPdf`、`QtSvg`、`QtVirtualKeyboard`、`QtQml*`、`QtQuick*` 一并拖进来，并打印 `Cannot resolve rpath` 的 ERROR。
→ 删 `PlugIns/platforminputcontexts`、`PlugIns/iconengines`、`PlugIns/imageformats/libqpdf.dylib`、上述 framework，以及 `qml/`。这些 ERROR 是删除前的噪声，不要当成失败。

**M04 Homebrew 传递依赖漏改（典型：`libbrotlicommon`）**
包内二进制仍指向 `/opt/homebrew/...`，换台机器就崩。
→ 遍历包内全部 Mach-O，用 `otool -L` 找 `/opt|/usr/local|/Users` 开头的依赖，`install_name_tool -change` 改成 `@executable_path/../Frameworks/...`。framework 形态要保留 `X.framework/Versions/A/X` 整段相对路径，不能只取 basename。

**M05 framework 的 install id 还是开发机路径**
`install_name_tool` 改依赖不会改 install id。
→ 逐文件用 `otool -D` 判断，别按目录名猜（`QtDBus.framework/Versions/A/QtDBus` 只是恰好同名）；改成 `@executable_path/../Frameworks/<相对路径>`。

**M06 残留的 Homebrew rpath 让程序加载系统库**
依赖已改成包内路径，但 `LC_RPATH` 还留着 `/opt/homebrew/Cellar/...`；装了同版本库的机器会优先加载系统副本，症状是「我这里好好的，别人那里闪退」。
→ 逐个 `-delete_rpath`。注意 `install_name_tool` 会破坏签名，**所有改写完成后统一重签**，再跑外部路径自检。

**M07 没有出包前自检**
→ 打包脚本最后必须扫描所有 Mach-O 的 `otool -L` 与 `otool -D`，`/opt/homebrew`、`/usr/local`、`/Users/` 三项都必须为 0 行，否则非零退出。本次 51 个 Mach-O 全部通过。

**M08 zip 里带进扩展属性，解压后签名校验失败**
`ditto -c -k --sequesterRsrc --keepParent` 是正确写法；暂存目录同样要在 `$TMPDIR`，并 `xattr -cr`。
→ 不要把 `.app` 直接丢进同步目录再压缩。

**M09 DMG 里用 AppleScript 摆图标，换台机器就不可复现**
Finder 自动化需要 GUI 会话与「辅助功能/自动化」授权，脚本在 CI 或无界面环境会卡住。
→ 卷内只放 `Mote.app` 与指向 `/Applications` 的符号链接，图标位置交给 Finder 默认网格；`hdiutil create -format UDZO -fs HFS+` 后用 `hdiutil verify` 校验。

**M10 拿上一次的 SHA256 核对新打的 DMG**
DMG 内含卷 UUID 与时间戳，**每次重建哈希都会变**。
→ 校验值必须在本次打包输出里现取（`stat -f%z` + `shasum -a 256`），不要复用旧值。

**M11 `--clean-dist` 不是默认行为**
默认只覆盖同名产物，否则「只想出 zip」会把手工保留的 DMG 一起删掉。
→ 明确区分两种语义；打包脚本用 `set -euo pipefail`，任何一步失败立即停。

**M12 打包脚本里另写一份版本号**
→ 只读构建产物 `Info.plist` 的 `CFBundleShortVersionString`（qmake 已展开 `@FULL_VERSION@`），脚本里不再写常量。产物命名统一用这个值。

**M13 Ad-hoc 签名 ≠ 可分发**
`codesign --force --deep --sign -` 只解决「本地能跑」；未公证的包从网络下载会被 Gatekeeper 拦。
→ 文档写清「右键 → 打开」；不要伪造公证，也不要承诺双击即开。

**M14 包体积预期**
`libicudata` 约 32MB，是包体主因；实测 zip 约 31MB、DMG 约 34MB、解压后 `.app` 约 75MB。
→ 想显著减小只能换不带 ICU 的 Qt 构建，属于构建链改造，不是打包参数能解决的。

### 15.2 Windows

**W01 直接把 macOS 的 `dist/` 拿去 Windows 用**
里面是 arm64 的 `.app`，Windows 无法运行，脚本第一步还会把 `dist/` 整个删掉。
→ Windows 必须从源码重新编译；跨机只传 `src/`、`resources/`、`Mote.pro`、`packaging/` 或直接 `git clone`。

**W02 用 `ditto --sequesterRsrc` 打跨平台源码包**
会把 macOS 扩展属性带进 zip，Windows 解压出 `__MACOSX/` 与资源叉文件。
→ 跨平台传源码用普通 zip 或 git；`ditto` 只用于 macOS 产物。

**W03 MSVC 与 MinGW 两套 Qt 混用**
用 MSVC 的 Qt 必须配 MSVC 工具链（`nmake`/`cl` 在 PATH），用 MinGW 的 Qt 必须 `mingw32-make`；两套 `bin` 同时进 PATH 时 `where qmake` 会命中错的那个。
→ 每个命令行只激活一套；MSVC 从「x64 Native Tools 命令提示符」启动。

**W04 构建路径含空格、中文或放在同步盘**
`nmake` 在含空格目录经常直接失败，MSVC 在中文路径下有兼容问题；OneDrive/坚果云会锁文件，导致脚本第 1 步 `rmdir /s /q build` 失败。
→ 用短英文路径（如 `C:\dev\mote`），并先关掉正在运行的 `Mote.exe`。

**W05 找不到 `Mote.exe`**
MSVC 产物在 `build\release\Mote.exe`，MinGW 在 `build\Mote.exe`。
→ 脚本两个位置都要查，找不到再报错。

**W06 漏掉平台插件，双击必闪退**
`platforms\qwindows.dll` 缺失时提示「could not find or load the Qt platform plugin windows」。
→ `windeployqt --release --compiler-runtime --no-translations --no-system-d3d-compiler --no-opengl-sw`，并在安装包构建前断言 `platforms\qwindows.dll` 存在。

**W07 `WebView2Loader.dll` 不在 exe 同级**
表现为启动即提示缺少 DLL，或「版本不匹配（缺少环境创建接口）」。
→ 从 SDK 的 `build/native/x64/` 复制到 exe 同级；qmake 里用 `QMAKE_POST_LINK` + `$(DESTDIR)` 自动复制，SDK 路径用 `WEBVIEW2_SDK` 覆盖默认的 `C:/dev/webview2sdk/pkg`。

**W08 关掉翻译后中文按钮又变英文**
`--no-translations` 会跳过整个 `translations\`。
→ 手工 `mkdir translations` 并只拷 `qtbase_zh_CN.qm`；不要为了一个文件把整个目录塞回去。

**W09 包体清理删过头或删不够**
该删：`opengl32sw.dll`、`d3dcompiler_47.dll`、`Qt6Pdf.dll`、`imageformats\qpdf.dll`、`Qt6Qml/Quick`、`qml\`、`*.pdb/*.exp/*.lib`。
不能删：`platforms\`、`imageformats\` 里实际用到的格式插件、`styles\`（若 windeployqt 生成了样式插件）、`WebView2Loader.dll`。
→ 按白名单思路清理，并在安装包脚本里做必需文件断言（`Mote.exe`、`WebView2Loader.dll`、`Qt6Core/Gui/Widgets`、`platforms\qwindows.dll`）。「装得上、跑不起来」是这里代价最高的错误。

**W10 MSVC 产物在干净机器上闪退**
依赖 VC++ 2015–2022 x64 运行库（`vcruntime140.dll`、`msvcp140.dll`）。
→ 要么目标机装 Redistributable，要么改用 MinGW + `--compiler-runtime`（带 `libgcc_s_seh-1.dll`、`libstdc++-6.dll`、`libwinpthread-1.dll`），做到解压即用。

**W11 未签名触发 SmartScreen**
→ 文档写明「更多信息 → 仍要运行」；不要假设用户能无障碍打开。

**W12 安装包版本号漂移**
`mote.iss` 不写默认版本，漏传 `/DMyAppVersion` 直接 `#error`；`build_installer.ps1` 从仓库根 `VERSION.txt` 读取后传入。
→ 版本号始终单一来源；手工编译时必须自己传参。

**W13 升级安装变成并存两份**
→ `AppId` 用固定 GUID（本仓 `{7C3E7A2B-4F6D-4E2A-9B7C-1D5E8F3A6C21}`），`UsePreviousAppDir=yes`；否则新版本装到新目录，旧版本文件残留。

**W14 安装需要管理员权限**
→ `PrivilegesRequired=lowest` + `DefaultDirName={localappdata}\Programs\Mote`，按用户安装；`ArchitecturesAllowed=x64compatible`，`MinVersion=10.0`。

**W15 `.md` 默认程序不要静默接管**
Win10 的 `FileExts\.md\UserChoice`（带 `Hash`）优先级高于 `Software\Classes`；Win11 还有 `UserChoiceLatest\ProgId`。旧版安装器改写这些值并删除 `UserChoice`，但 `Hash` 无法可靠重算，结果是「设了但不生效」，卸载也容易留残留。
→ 安装器只注册独立 ProgID `Mote.md` 并写入 `.md\OpenWithProgids`，**不写** `UserChoice` / `UserChoiceLatest` / `Software\Classes\.md` 默认值。默认程序交给用户在系统「默认应用」里选；首次启动检测到 `.md` 未指向 Mote 时提示一次（`HKCU\Software\Mote\MdAssociationGuideShown` 记录），并打开 `ms-settings:defaultapps`（Win10 用 `control.exe /name Microsoft.DefaultPrograms`）。覆盖安装/卸载时清理旧版写入的 `UserChoiceLatest\ProgId` 与 `.md` 默认值（有旧备份则还原，否则删除）。

**W16 关联改了，图标与右键菜单不刷新**
`ChangesAssociations=yes` 只管安装阶段。
→ 安装 `ssPostInstall` 与卸载 `usUninstall` 各调一次 `SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0)`。

**W17 覆盖安装时 DLL 被占用**
→ `CloseApplications=yes` 让 Inno 通过 Restart Manager 检测并提示关闭正在运行的 Mote；`RestartApplications=no`，不要替用户自动拉起。

**W18 WebView2 Runtime 缺失时静默失败**
→ 安装时查 `HKLM\SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}\pv`（32/64 位与 HKCU 各查一遍），缺失时给出微软下载链接，别让用户面对白窗口。

**W19 打包脚本输出中文乱码**
批处理默认代码页不是 GBK。
→ 开头 `chcp 936`；含中文的路径与提示都放在这个代码页下，PowerShell 部分单独用 `-NoProfile -ExecutionPolicy Bypass`。

**W20 `app.rc` 图标找不到**
`rc.exe` 的相对路径以 `.rc` 所在目录为基准；某些环境下找不到 `app.ico`。
→ 保持 `.rc` 与 `app.ico` 同目录；必要时在 `.rc` 里改绝对路径。

**W21 版本号三处不同步**
`app.rc` 由 rc.exe 直接编译，qmake 不替换。
→ `FILEVERSION`、`PRODUCTVERSION`、字符串块三处手工同步；提交信息里注明。

### 15.3 两端共用的交付前自检

- 在一台**没装 Qt**的干净机器上解压/安装后双击，无「缺少 DLL / 平台插件」。
- 打开内置 `samples/welcome.md`：标题、表格、代码块底色、图片、任务列表全正常。
- 代码块用 JetBrains Mono（不依赖系统字体），`licenses/` 内有 OFL 与 AGPL 全文。
- 关联/拖放/命令行传参三条打开路径都试一次。
- 记录产物字节数与 SHA256，并核对发行说明里的数字（DMG 每次重建都会变）。
