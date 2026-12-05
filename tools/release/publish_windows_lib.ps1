# publish_windows.ps1 的实现函数。由入口 dot-source；依赖入口定义的 Fail。
# 这些函数共享调用方变量，但通过参数显式传递发布路径与版本信息。

function Import-EnvFile([string]$path) {
    if (-not (Test-Path $path)) { return }
    Get-Content $path | ForEach-Object {
        $line = $_.Trim()
        if (-not $line -or $line.StartsWith("#")) { return }
        $pair = $line -split "=", 2
        if ($pair.Count -ne 2) { return }
        $name = $pair[0].Trim()
        if ($name -match '^export\s+(.+)$') { $name = $Matches[1].Trim() }
        $value = $pair[1].Trim().Trim('"').Trim("'")
        if ($name) { Set-Item -Path "Env:$name" -Value $value }
    }
}

# 从 zip 内 Mote.exe 的 MOTE_BUILD 标记兜底识别构建号，并与 CMakeCache 交叉校验。
function Complete-WindowsBuild {
    param(
        [string]$Root,
        [string]$Build,
        [string]$BuildSource,
        [string]$ZipPath
    )

    if ([string]::IsNullOrWhiteSpace($Build)) {
        if ([string]::IsNullOrWhiteSpace($ZipPath)) {
            $ZipPath = Join-Path $Root "dist\Mote-Windows.zip"
        }
        if (Test-Path -LiteralPath $ZipPath) {
            Add-Type -AssemblyName System.IO.Compression.FileSystem
            $zipForBuild = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $ZipPath).Path)
            try {
                $entryForBuild = $zipForBuild.Entries | Where-Object {
                    $_.FullName.EndsWith("Mote.exe", [StringComparison]::OrdinalIgnoreCase)
                } | Select-Object -First 1
                if ($entryForBuild) {
                    $tmpExe = Join-Path $env:TEMP ("mote-build-" + [guid]::NewGuid().ToString("N") + ".exe")
                    [IO.Compression.ZipFileExtensions]::ExtractToFile($entryForBuild, $tmpExe)
                    try {
                        $ascii = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($tmpExe))
                        $m = [regex]::Match($ascii, 'MOTE_BUILD=(\d+)')
                        if ($m.Success) {
                            $Build = $m.Groups[1].Value
                            $BuildSource = "zip 内 Mote.exe"
                        }
                    } finally {
                        Remove-Item $tmpExe -Force -ErrorAction SilentlyContinue
                    }
                }
            } finally {
                $zipForBuild.Dispose()
            }
        }
        if ([string]::IsNullOrWhiteSpace($Build)) {
            Fail "无法自动确定构建号：CMakeCache 与 zip 内 Mote.exe 都没有 MOTE_BUILD 标记。请先跑 tools\package\package_windows.ps1（会自动生成构建号并编译），或用 -Build 显式传入"
        }
    }
    if ($Build -notmatch '^\d+$') { Fail "非法构建号：$Build（应为纯数字）" }

    # 二次验证：和 CMakeCache 里的 MOTE_BUILD 一致（防止 shell 手动传 -Build 与编译值不同步）
    $cachePath = Join-Path $Root "build\windows\CMakeCache.txt"
    if (Test-Path -LiteralPath $cachePath) {
        $cacheText = Get-Content -LiteralPath $cachePath -Raw
        $cachedMatch = [regex]::Match($cacheText, 'MOTE_BUILD:[A-Z]+=(\d+)')
        if ($cachedMatch.Success) {
            $cachedBuild = $cachedMatch.Groups[1].Value
            if ($cachedBuild -ne $Build) {
                Fail "-Build $Build 与编译时 CMakeCache MOTE_BUILD=$cachedBuild 不一致；请保持同步（或清理 build 目录重编）"
            }
            Write-Host "构建号：$Build（来源 $BuildSource，CMakeCache 一致 ✓）"
        } else {
            Write-Host "构建号：$Build（来源 $BuildSource，CMakeCache 未找到 MOTE_BUILD，跳过二次验证）"
        }
    } else {
        Write-Host "构建号：$Build（来源 $BuildSource，无 CMakeCache，跳过二次验证）"
    }

    return @{ Build = $Build; BuildSource = $BuildSource; ZipPath = $ZipPath }
}

# 校验绿色包必需文件、无 Qt 产物，并返回 zip 内 Mote.exe 的文件版本。
function Test-WindowsPackage {
    param([string]$ZipFull)

    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead($ZipFull)
    try {
        # Compress-Archive 写的是反斜杠分隔，统一成正斜杠再比对
        $names = $archive.Entries | ForEach-Object { $_.FullName -replace '\\', '/' }
        foreach ($required in @("Mote.exe", "WebView2Loader.dll", "web/editor.html",
                                "fonts/JetBrainsMono-Light.ttf")) {
            $hit = $names | Where-Object { $_.EndsWith($required, [StringComparison]::OrdinalIgnoreCase) }
            if (-not $hit) { Fail "zip 缺少 $required" }
        }
        $qt = $names | Where-Object {
            $_ -match "(^|/)Qt6.*\.dll$" -or $_ -match "(^|/)platforms/qwindows\.dll$"
        }
        if ($qt) { Fail ("zip 里出现 Qt 产物：" + ($qt -join ", ")) }

        # 从 zip 里取 Mote.exe 的版本号：以产物为准，避免目录里留着旧 exe 时误判
        $entry = $archive.Entries | Where-Object {
            $_.FullName.EndsWith("Mote.exe", [StringComparison]::OrdinalIgnoreCase)
        } | Select-Object -First 1
        $tempExe = Join-Path $env:TEMP ("mote-publish-" + [guid]::NewGuid().ToString("N") + ".exe")
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $tempExe)
        try {
            return (Get-Item $tempExe).VersionInfo.FileVersion
        } finally {
            Remove-Item $tempExe -Force -ErrorAction SilentlyContinue
        }
    } finally {
        $archive.Dispose()
    }
}

# 一次上传 zip、清单、信封，以及可选 setup 和发布说明。
function Publish-WindowsArtifacts {
    param(
        [string]$Python,
        [string]$ZipFull,
        [string]$RemoteName,
        [string]$ProductDir,
        [string]$ManifestPath,
        [string]$ManifestKey,
        [string]$EnvelopePath,
        [string]$EnvelopeKey,
        [string]$SetupFull,
        [string]$V2SetupName,
        [string]$NotesFile,
        [string]$NotesKey
    )

    $uploadScript = Join-Path $env:TEMP "mote-publish-upload.py"
    $pythonCode = @'
import os, oss2
bucket, region = os.environ["OSS_BUCKET"], os.environ["OSS_REGION"]
endpoint = f"https://oss-{region}.aliyuncs.com"
bkt = oss2.Bucket(oss2.Auth(os.environ["OSS_ACCESS_KEY_ID"],
                            os.environ["OSS_ACCESS_KEY_SECRET"]), endpoint, bucket)
bkt.put_object_from_file(os.environ["UPLOAD_ZIP_KEY"], os.environ["UPLOAD_ZIP_PATH"],
                         headers={"Cache-Control": "public, max-age=31536000, immutable",
                                  "Content-Type": "application/zip"})
bkt.put_object_from_file(os.environ["UPLOAD_MANIFEST_KEY"], os.environ["UPLOAD_MANIFEST_PATH"],
                         headers={"Cache-Control": "no-cache, max-age=60",
                                  "Content-Type": "application/json"})
bkt.put_object_from_file(os.environ["UPLOAD_ENVELOPE_KEY"], os.environ["UPLOAD_ENVELOPE_PATH"],
                         headers={"Cache-Control": "no-cache, max-age=60",
                                  "Content-Type": "application/json"})
setup_key = os.environ.get("UPLOAD_SETUP_KEY")
if setup_key:
    bkt.put_object_from_file(setup_key, os.environ["UPLOAD_SETUP_PATH"],
                             headers={"Cache-Control": "public, max-age=31536000, immutable",
                                      "Content-Type": "application/octet-stream"})
notes_key = os.environ.get("UPLOAD_NOTES_KEY")
if notes_key:
    bkt.put_object_from_file(notes_key, os.environ["UPLOAD_NOTES_PATH"],
                             headers={"Cache-Control": "public, max-age=3600",
                                      "Content-Type": "text/html; charset=utf-8"})
print("  zip          -> " + os.environ["UPLOAD_ZIP_KEY"])
print("  manifest.json-> " + os.environ["UPLOAD_MANIFEST_KEY"])
print("  manifest.sig -> " + os.environ["UPLOAD_ENVELOPE_KEY"])
if setup_key:
    print("  setup        -> " + setup_key)
if notes_key:
    print("  release-notes-> " + notes_key)
'@
    [IO.File]::WriteAllText($uploadScript, $pythonCode, (New-Object System.Text.UTF8Encoding($false)))

    $env:UPLOAD_ZIP_PATH = $ZipFull
    $env:UPLOAD_ZIP_KEY = "$ProductDir/$RemoteName"
    $env:UPLOAD_MANIFEST_PATH = $ManifestPath
    $env:UPLOAD_MANIFEST_KEY = $ManifestKey
    $env:UPLOAD_ENVELOPE_PATH = $EnvelopePath
    $env:UPLOAD_ENVELOPE_KEY = $EnvelopeKey
    if ($SetupFull) {
        $env:UPLOAD_SETUP_PATH = $SetupFull
        $env:UPLOAD_SETUP_KEY = "$ProductDir/$V2SetupName"
    } else {
        Remove-Item Env:UPLOAD_SETUP_PATH -ErrorAction SilentlyContinue
        Remove-Item Env:UPLOAD_SETUP_KEY -ErrorAction SilentlyContinue
    }
    if ($NotesKey) {
        $env:UPLOAD_NOTES_PATH = $NotesFile
        $env:UPLOAD_NOTES_KEY = $NotesKey
    } else {
        Remove-Item Env:UPLOAD_NOTES_PATH -ErrorAction SilentlyContinue
        Remove-Item Env:UPLOAD_NOTES_KEY -ErrorAction SilentlyContinue
    }
    & $Python $uploadScript
    if ($LASTEXITCODE -ne 0) { Fail "上传失败（python 退出码 $LASTEXITCODE）" }
}

# 普通 CDN 可读性检查只告警；manifest.sig 的强制一致性校验仍由入口执行。
function Test-WindowsDownloads {
    param(
        [string]$DownloadUrl,
        [int64]$Size,
        [string]$ManifestUrl,
        [string]$Version,
        [string]$Sha256,
        [string]$SetupFull,
        [string]$SetupUrl,
        [int64]$SetupSize
    )

    $ProgressPreference = "SilentlyContinue"
    try {
        $head = Invoke-WebRequest -Uri $DownloadUrl -Method Head -UseBasicParsing -TimeoutSec 30
        if ($head.StatusCode -eq 200 -and [int64]$head.Headers["Content-Length"] -eq $Size) {
            Write-Host "  ✓ zip 可下载，长度与本地一致（$Size 字节）"
        } else {
            Write-Host "  ✗ zip 校验异常：HTTP $($head.StatusCode) 长度 $($head.Headers['Content-Length'])"
        }
    } catch {
        Write-Host "  ✗ zip 不可访问：$($_.Exception.Message)（检查 CDN 缓存或 bucket 权限）"
    }

    try {
        $live = Invoke-WebRequest -Uri $ManifestUrl -UseBasicParsing -TimeoutSec 30
        # PowerShell 5.1 的 ConvertTo-Json 会在冒号后补两个空格，正则不能写死一个空格
        $shaPattern = [regex]::Escape($Sha256)
        $versionPattern = '"version":\s*"' + [regex]::Escape($Version) + '"'
        $setupPattern = '"setup":\s*\{[\s\S]*?"url":\s*"' + [regex]::Escape($SetupUrl) + '"'
        if ($live.StatusCode -eq 200 -and $live.Content -match $shaPattern -and
            $live.Content -match $versionPattern -and
            (-not $SetupFull -or $live.Content -match $setupPattern)) {
            Write-Host "  ✓ manifest.json 版本与 SHA256 均与产物一致"
        } else {
            Write-Host "  ✗ manifest.json 内容异常：$($live.Content)"
        }
    } catch {
        Write-Host "  ✗ manifest.json 不可访问：$($_.Exception.Message)"
    }

    if ($SetupFull) {
        try {
            $head = Invoke-WebRequest -Uri $SetupUrl -Method Head -UseBasicParsing -TimeoutSec 30
            if ($head.StatusCode -eq 200 -and [int64]$head.Headers["Content-Length"] -eq $SetupSize) {
                Write-Host "  ✓ 安装包可下载，长度与本地一致（$SetupSize 字节）"
            } else {
                Write-Host "  ✗ 安装包校验异常：HTTP $($head.StatusCode) 长度 $($head.Headers['Content-Length'])"
            }
        } catch {
            Write-Host "  ✗ 安装包不可访问：$($_.Exception.Message)"
        }
    }
}
