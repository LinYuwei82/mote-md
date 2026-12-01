; ============================================================
;  Mote Windows 安装包（Inno Setup 6）
;
;  构建方式（先准备绿色版目录 dist\Mote-Windows）：
;    powershell -ExecutionPolicy Bypass -File packaging\build_installer.ps1
;
;  版本号由 build_installer.ps1 从仓库根 VERSION.txt 读取，再以 /DMyAppVersion 传入；
;  手工编译时必须自己传：ISCC.exe /DMyAppVersion=1.0.4 packaging\mote.iss
;
;  安装形态：按用户安装（LocalAppData），无需管理员；带卸载程序。
;  .md 关联：只注册独立 ProgID Mote.md 并写入「打开方式」列表（OpenWithProgids），
;  不静默改写 UserChoice / UserChoiceLatest；默认程序由用户在系统设置里自行选择。
;  卸载时清理本安装器写入的关联项（含旧版本遗留的无效写入）。
;  WebView2：可选任务，缺少运行时时联网下载官方 Evergreen 安装器并静默安装
;            （该安装器按机器安装，会请求一次管理员权限）。
; ============================================================

#define MyAppName "Mote"
#define MyAppPublisher "Mote"
#define MyAppExeName "Mote.exe"
#define MyAppProgId "Mote.md"
#define MyAppUrl "https://go.microsoft.com/fwlink/p/?LinkId=2124703"

; 文件里不写默认版本：漏传 /DMyAppVersion 时直接编译失败，
; 避免安装包悄悄带上与 VERSION.txt 不一致的版本号
#ifndef MyAppVersion
  #error MyAppVersion 未定义：请用 ISCC /DMyAppVersion=x.y.z 编译（build_installer.ps1 会自动读取仓库根 VERSION.txt）
#endif

[Setup]
; 固定 AppId：升级安装会识别旧版本并原地覆盖
AppId={{7C3E7A2B-4F6D-4E2A-9B7C-1D5E8F3A6C21}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
VersionInfoVersion={#MyAppVersion}
DefaultDirName={localappdata}\Programs\Mote
DefaultGroupName={#MyAppName}
UninstallDisplayName={#MyAppName} {#MyAppVersion}
UninstallDisplayIcon={app}\{#MyAppExeName}
SetupIconFile=..\resources\win\app.ico
OutputDir=..\dist
OutputBaseFilename=Mote-Setup-{#MyAppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
DisableProgramGroupPage=yes
AllowNoIcons=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
UsePreviousAppDir=yes
; 安装前检测正在运行的 Mote（Restart Manager）并提示关闭
CloseApplications=yes
RestartApplications=no
; 改动注册表关联后通知资源管理器刷新 .md 的图标与右键菜单
; （安装阶段的刷新由本指令负责，卸载阶段的改动由 [Code] 里的 SHChangeNotify 补上）
ChangesAssociations=yes

[Languages]
; 本机 Inno Setup 未附带中文语言文件，向导界面使用内置英文；
; 任务说明与提示文案仍是中文。
Name: "en"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; GroupDescription: "附加任务："
Name: "associatemd"; Description: "将 .md 加入「打开方式」列表（不修改当前默认程序）"; GroupDescription: "文件关联："
; 运行时时不显示该任务；缺少时默认勾选，仍可由用户取消
Name: "webview2"; Description: "安装 Microsoft Edge WebView2 Runtime（缺少时界面无法显示，需联网下载并请求管理员权限）"; GroupDescription: "运行组件："; Check: not IsWebView2Installed

[Files]
; 直接使用绿色版目录，安装内容与 zip 完全一致
Source: "..\dist\Mote-Windows\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"
Name: "{group}\卸载 {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
; WebView2 必须先装好，否则 Mote 启动后只能显示提示页
Filename: "{tmp}\MicrosoftEdgeWebview2Setup.exe"; Parameters: "/silent /install"; StatusMsg: "正在安装 Microsoft Edge WebView2 Runtime..."; Flags: waituntilterminated runhidden; Check: ShouldRunWebView2Installer; AfterInstall: WebView2InstallFinished
Filename: "{app}\{#MyAppExeName}"; Description: "启动 {#MyAppName}"; Flags: nowait postinstall skipifsilent
; 应用内更新：/RELAUNCH=1 时静默安装完成后自动启动新版本
Filename: "{app}\{#MyAppExeName}"; Description: "启动 {#MyAppName}"; Flags: nowait; Check: ShouldRelaunch

[Registry]
; ---- 独立 ProgID：Mote.md ----
Root: HKCU; Subkey: "Software\Classes\{#MyAppProgId}"; ValueType: string; ValueName: ""; ValueData: "Mote Markdown 文档"; Flags: uninsdeletekey; Tasks: associatemd
Root: HKCU; Subkey: "Software\Classes\{#MyAppProgId}"; ValueType: string; ValueName: "FriendlyTypeName"; ValueData: "Mote Markdown 文档"; Tasks: associatemd
Root: HKCU; Subkey: "Software\Classes\{#MyAppProgId}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#MyAppExeName},0"; Tasks: associatemd
Root: HKCU; Subkey: "Software\Classes\{#MyAppProgId}\shell\open"; ValueType: string; ValueName: ""; ValueData: "在 Mote 中打开"; Tasks: associatemd
Root: HKCU; Subkey: "Software\Classes\{#MyAppProgId}\shell\open"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "{#MyAppName}"; Tasks: associatemd
Root: HKCU; Subkey: "Software\Classes\{#MyAppProgId}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#MyAppExeName}"" ""%1"""; Tasks: associatemd

; ---- .md「打开方式」列表（只登记，不改默认程序）----
; 默认程序由用户在「设置 → 默认应用」里选择；安装器不写 UserChoice。
Root: HKCU; Subkey: "Software\Classes\.md\OpenWithProgids"; ValueType: string; ValueName: "{#MyAppProgId}"; ValueData: ""; Flags: uninsdeletevalue; Tasks: associatemd

; ---- 右键「用 Mote 打开」（不依赖默认程序，只在本扩展上增加菜单项）----
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.md\shell\Mote"; ValueType: string; ValueName: ""; ValueData: "用 Mote 打开"; Flags: uninsdeletekey; Tasks: associatemd
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.md\shell\Mote"; ValueType: string; ValueName: "Icon"; ValueData: "{app}\{#MyAppExeName},0"; Tasks: associatemd
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.md\shell\Mote\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#MyAppExeName}"" ""%1"""; Tasks: associatemd

[Code]
const
  MdClassesKey = 'Software\Classes\.md';
  // 旧版（≤1.0.39）安装器把原默认值备份在这里；仅用于升级时还原一次
  LegacyBackupKey = 'Software\Mote\Installer';
  // Windows 10/11 的「打开方式」缓存；旧版安装器会静默改写它
  FileExtsKey = 'Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\.md';
  UserChoiceLatestKey = FileExtsKey + '\UserChoiceLatest';
  UserChoiceLatestProgIdKey = UserChoiceLatestKey + '\ProgId';
  // SHChangeNotify 的事件/标志：关联变化 + 传 PIDL
  SHCNE_ASSOCCHANGED = $08000000;
  SHCNF_IDLIST = $0000;

// 卸载时我们自己改的是注册表，ChangesAssociations 只覆盖安装阶段，
// 这里显式通知一次，让 .md 图标与右键菜单立刻恢复。
procedure SHChangeNotify(wEventId: Integer; uFlags: Cardinal; dwItem1, dwItem2: Cardinal);
  external 'SHChangeNotify@shell32.dll stdcall';

var
  // 只有下载成功的安装器才允许执行，避免网络中断留下半截文件
  WebView2SetupReady: Boolean;

// 应用内更新时由 updater 传入 /RELAUNCH=1：静默安装结束后重新启动 Mote
function ShouldRelaunch(): Boolean;
begin
  Result := ExpandConstant('{param:RELAUNCH|0}') = '1';
end;

function IsSilentMode(): Boolean;
var
  Tail: String;
begin
  Tail := ' ' + Uppercase(GetCmdTail) + ' ';
  Result := (Pos(' /SILENT ', Tail) > 0) or (Pos(' /VERYSILENT ', Tail) > 0);
end;

function IsWebView2Installed(): Boolean;
var
  Version: String;
  RuntimeId: String;
begin
  RuntimeId := '{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}';
  Result :=
    (RegQueryStringValue(HKLM, 'SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\' + RuntimeId, 'pv', Version) and (Version <> ''))
    or (RegQueryStringValue(HKLM, 'SOFTWARE\Microsoft\EdgeUpdate\Clients\' + RuntimeId, 'pv', Version) and (Version <> ''))
    or (RegQueryStringValue(HKCU, 'Software\Microsoft\EdgeUpdate\Clients\' + RuntimeId, 'pv', Version) and (Version <> ''));
end;

// 官方 Evergreen Bootstrapper：带 /silent /install 静默安装（按机器安装，会请求管理员权限）
function WebView2SetupPath(): String;
begin
  Result := ExpandConstant('{tmp}\MicrosoftEdgeWebview2Setup.exe');
end;

// 可选任务默认勾选；已经装过运行时的机器不显示该任务（[Tasks] 的 Check）
function ShouldRunWebView2Installer(): Boolean;
begin
  Result := WizardIsTaskSelected('webview2')
    and not IsWebView2Installed()
    and WebView2SetupReady
    and FileExists(WebView2SetupPath());
end;

// 下载失败会抛异常，这里统一转成 Boolean（下载成功返回字节数）
function DownloadWebView2Setup(): Boolean;
var
  Size: Int64;
begin
  Result := False;
  try
    Size := DownloadTemporaryFile('{#MyAppUrl}', 'MicrosoftEdgeWebview2Setup.exe', '', nil);
    Result := Size > 0;
  except
    Log('下载 WebView2 安装程序失败：' + GetExceptionMessage);
  end;
end;

// 复制文件之前先下载安装器；下载失败不阻断 Mote 安装，只做提示
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  WebView2SetupReady := False;
  if not WizardIsTaskSelected('webview2') or IsWebView2Installed() then
    Exit;
  WebView2SetupReady := DownloadWebView2Setup();
  if (not WebView2SetupReady) and (not IsSilentMode()) then
    MsgBox('未能下载 WebView2 安装程序，可能是网络不可用。' + #13#10 + #13#10 +
           'Mote 会照常安装，但缺少运行时时界面无法显示。安装完成后可重新运行本安装包，或访问：' + #13#10 +
           '{#MyAppUrl}', mbInformation, MB_OK);
end;

// [Run] 结束后复查：用户取消 UAC 或安装失败时给出可操作提示
procedure WebView2InstallFinished();
begin
  if IsWebView2Installed() or IsSilentMode() then
    Exit;
  MsgBox('WebView2 Runtime 仍未安装成功（可能取消了管理员授权）。' + #13#10 + #13#10 +
         'Mote 已经安装，但缺少该组件时界面无法显示。请手动安装后重新打开 Mote，或访问：' + #13#10 +
         '{#MyAppUrl}', mbError, MB_OK);
end;

// 旧版安装器（≤1.0.39）会静默改写 .md 的默认程序：写 Software\Classes\.md
// 默认值，并写 FileExts\.md\UserChoiceLatest\ProgId。新版不再做这种写入，
// 覆盖安装或卸载时把旧版留下的项还原/删除，避免用户以为默认程序仍被接管。
// 只在当前值仍指向本程序时才动；用户后来手动换过默认程序的不碰。
procedure CleanupLegacyAssociationWrites();
var
  Current: String;
  Previous: String;
  Had: Cardinal;
begin
  // ---- FileExts\.md\UserChoiceLatest\ProgId ----
  if RegQueryStringValue(HKCU, UserChoiceLatestProgIdKey, '', Current) and
     (CompareText(Current, '{#MyAppProgId}') = 0) then
  begin
    RegDeleteValue(HKCU, UserChoiceLatestProgIdKey, '');
    RegDeleteKeyIfEmpty(HKCU, UserChoiceLatestProgIdKey);
    RegDeleteKeyIfEmpty(HKCU, UserChoiceLatestKey);
  end;

  // ---- Software\Classes\.md 默认值 ----
  // 有旧版备份就还原安装前的值，否则删除本程序写入的默认值。
  if RegQueryStringValue(HKCU, MdClassesKey, '', Current) and
     (CompareText(Current, '{#MyAppProgId}') = 0) then
  begin
    if RegQueryDWordValue(HKCU, LegacyBackupKey, 'HadMdClass', Had) and (Had <> 0) and
       RegQueryStringValue(HKCU, LegacyBackupKey, 'MdClass', Previous) then
      RegWriteStringValue(HKCU, MdClassesKey, '', Previous)
    else
      RegDeleteValue(HKCU, MdClassesKey, '');
  end;

  // 旧版备份只服务于上面两步；UserChoice 的 Hash 已失效，不做还原（也不写入）。
  RegDeleteKeyIncludingSubkeys(HKCU, LegacyBackupKey);
end;

// 删除本安装器写入的全部关联项。卸载时做兜底（[Registry] 的 uninsdelete*
// 已经处理过一遍）；升级时若用户取消勾选关联任务，也用它清掉上一版留下的项。
procedure RemoveOwnedRegistration();
begin
  RegDeleteValue(HKCU, 'Software\Classes\.md\OpenWithProgids', '{#MyAppProgId}');
  RegDeleteKeyIfEmpty(HKCU, 'Software\Classes\.md\OpenWithProgids');
  RegDeleteKeyIncludingSubkeys(HKCU, 'Software\Classes\{#MyAppProgId}');
  RegDeleteKeyIncludingSubkeys(HKCU, 'Software\Classes\SystemFileAssociations\.md\shell\Mote');
  RegDeleteKeyIfEmpty(HKCU, 'Software\Classes\SystemFileAssociations\.md\shell');
  RegDeleteKeyIfEmpty(HKCU, 'Software\Classes\SystemFileAssociations\.md');
  RegDeleteKeyIfEmpty(HKCU, 'Software\Classes\SystemFileAssociations');
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
  begin
    // 覆盖安装：先清掉旧版对默认程序的无效写入，再按新版只登记 ProgID
    CleanupLegacyAssociationWrites();
    // 用户这次不想要关联：把上一版写入的 ProgID / 打开方式一并清掉
    if not WizardIsTaskSelected('associatemd') then
      RemoveOwnedRegistration();
  end;
  // 关联写完后通知资源管理器，让 .md 图标与右键菜单立即生效
  if (CurStep = ssPostInstall) and WizardIsTaskSelected('associatemd') then
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
  begin
    // [Registry] 的 uninsdelete* 已处理大部分项；这里兜底清一遍，
    // 并删除旧版遗留项与一次性引导标记（重装后能再次提示）。
    RemoveOwnedRegistration();
    CleanupLegacyAssociationWrites();
    RegDeleteValue(HKCU, 'Software\Mote', 'MdAssociationGuideShown');
    // 关联已清理，通知资源管理器刷新图标与右键菜单
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0);
  end;
end;
