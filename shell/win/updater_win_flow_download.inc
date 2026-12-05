// 旧 WinHTTP 下载流程的准备、后台校验与安装分支。

bool prepare_legacy_download(HWND hwnd, const UpdateTarget &target,
                             std::filesystem::path &dest, std::error_code &ec)
{
    // 安装版会覆盖当前目录的可执行文件，绿色版要求用户解压覆盖也得先退出；
    // 两条路径都要先保存，否则 quit 流程可能因保存确认而被用户取消，更新包已下载却退出不了
    if (g_is_dirty && g_is_dirty()) {
        MoteAlert(hwnd, L"请先保存", "文档有未保存的修改，保存后再更新。");
        return false;
    }
    if (target.url.empty()) {
        MoteAlert(hwnd, L"检查更新失败", "更新清单缺少当前安装形态对应的更新包。");
        return false;
    }
    if (target.sha256.empty()) {
        MoteAlert(hwnd, L"无法校验更新包", "更新清单缺少 SHA256，已取消下载。");
        return false;
    }

    wchar_t temp[MAX_PATH] = {};
    if (GetTempPathW(MAX_PATH, temp) == 0) {
        MoteAlert(hwnd, L"下载失败", "无法定位临时目录。");
        return false;
    }
    const std::filesystem::path dir = std::filesystem::path(temp) / L"Mote-update";
    std::filesystem::create_directories(dir, ec);
    dest = dir / url_file_name(utf8_to_wide(target.url));
    std::filesystem::remove(dest, ec);
    return true;
}

bool download_legacy_with_retries(const std::wstring &url,
                                  const std::filesystem::path &dest, DownloadState *state)
{
    constexpr int kMaxAttempts = 3;
    constexpr int kRetryIntervalMs = 2000;

    bool ok = false;
    for (int attempt = 1; attempt <= kMaxAttempts; ++attempt) {
        bool retryable = false;
        if (log_enabled())
            update_log("download attempt %d/%d", attempt, kMaxAttempts);
        ok = download_file(url, dest, state, &retryable);
        if (ok)
            break;
        // 用户点了取消：不再重试
        if (state->cancel.load())
            break;
        // 不可重试（地址非法 / 磁盘权限 / 4xx）：直接放弃
        if (!retryable) {
            if (log_enabled())
                update_log("download failed (non-retryable): %s",
                           wide_to_utf8(state->error).c_str());
            break;
        }
        if (attempt < kMaxAttempts) {
            if (log_enabled())
                update_log("download failed (retryable), sleep %d ms before retry",
                           kRetryIntervalMs);
            std::this_thread::sleep_for(std::chrono::milliseconds(kRetryIntervalMs));
            // 重置进度条，让 UI 重新从 0 开始
            state->written.store(0);
            state->expected_size.store(0);
        }
    }
    return ok;
}

bool verify_legacy_download(const std::filesystem::path &dest, DownloadState *state)
{
    // 判定链已在引擎里验过清单签名；这里对下载时使用的同一份
    // manifest_text 复验一次，属纵深防御（防判定后被内存篡改等极端情况）
    std::string verify_error;
    mote::VerifiedUpdateManifest verified_manifest;
    if (!verifyAndExtractUpdateManifest(state->manifest_text, kUpdateManifestPublicKey,
                                        &verified_manifest, &verify_error,
                                        kUpdateManifestKeyId)
        || verified_manifest.payload.empty()) {
        state->error = L"更新清单验签失败，已放弃更新。";
        if (log_enabled())
            update_log("manifest verify failed: %s", verify_error.c_str());
        return false;
    }

    std::string actual;
    if (!sha256_file(dest, &actual)) {
        state->error = L"无法计算下载文件的哈希";
        return false;
    }
    if (!equals_ignore_case(actual, state->expected_sha256)) {
        state->error = L"更新包校验失败（SHA256 不一致），已删除下载内容。";
        return false;
    }
    return true;
}

void run_legacy_download_worker(const std::wstring &url, const std::filesystem::path &dest,
                                DownloadState *state)
{
    bool ok = download_legacy_with_retries(url, dest, state);
    if (ok)
        ok = verify_legacy_download(dest, state);
    state->ok = ok;
    state->finished = true;
}

void show_legacy_download_failure(HWND hwnd, const std::filesystem::path &dest,
                                  DownloadState *state, std::error_code &ec)
{
    std::filesystem::remove(dest, ec);
    if (state->cancel && state->error.empty()) {
        if (log_enabled())
            update_log("download cancelled");
        return;
    }
    if (log_enabled())
        update_log("download failed: %s", wide_to_utf8(state->error).c_str());
    MoteAlert(hwnd, L"更新失败",
              state->error.empty() ? "下载更新包失败。" : wide_to_utf8(state->error));
}

void finish_legacy_install(HWND hwnd, const std::filesystem::path &dest, bool installer)
{
    if (installer) {
        // /RELAUNCH=1 由 mote.iss 的 [Run] 识别，安装完成后自动启动新版本
        const std::wstring params =
            L"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CLOSEAPPLICATIONS /RELAUNCH=1";
        const HINSTANCE launched =
            ShellExecuteW(hwnd, L"open", dest.c_str(), params.c_str(), nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(launched) <= 32) {
            MoteAlert(hwnd, L"无法启动安装程序",
                      "更新包已下载，请手动运行：\n" + wide_to_utf8(dest.wstring()));
            return;
        }
        if (log_enabled())
            update_log("installer launched, quitting");
        if (g_quit)
            g_quit();
        return;
    }

    // 绿色版：Mote.exe 正在运行，覆盖前必须先退出，否则解压会被「文件被占用」挡住
    MoteAlert(hwnd, L"更新包已下载",
              "已通过清单签名与 SHA256 校验：\n" + wide_to_utf8(dest.wstring())
                  + "\n\n将打开所在文件夹并退出 Mote，解压覆盖后重新打开即可。");
    const std::wstring args = L"/select,\"" + dest.wstring() + L"\"";
    ShellExecuteW(hwnd, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    if (g_quit)
        g_quit();
}
