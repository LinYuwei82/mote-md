// Fenestra 下载/安装流程：
//   下载     fns::updater::Updater::download_async（流式进度 + 取消 + 重试 + SHA256）
//   安装     fns::updater::ApplyStrategy（Inno 静默安装 / 绿色包整树替换）
//   UI       仍是本壳的 TaskDialog，进度节流在这里（框架不节流）。
//
// 清单格式与判定仍由 mote::UpdateEngine 负责，本文件只替换「怎么下载、怎么落地」。

HRESULT CALLBACK download_dialog_callback(HWND hwnd, UINT msg, WPARAM, LPARAM, LONG_PTR data)
{
    auto *state = reinterpret_cast<DownloadState *>(data);
    switch (msg) {
    case TDN_TIMER:
        if (state->finished.load()) {
            SendMessageW(hwnd, TDM_CLICK_BUTTON, IDOK, 0);
        } else {
            const long long written = state->written.load();
            const long long expected = state->expected_size.load();
            std::wstring text;
            if (expected > 0) {
                const int pct = static_cast<int>(written * 100 / expected);
                text = std::to_wstring(pct) + L"% — "
                    + (written > 0 ? human_size(written) : L"0 MB")
                    + L" / " + human_size(expected);
                SendMessageW(hwnd, TDM_SET_PROGRESS_BAR_POS, pct, 0);
            } else {
                text = L"已下载 " + (written > 0 ? human_size(written) : L"0 MB");
            }
            SendMessageW(hwnd, TDM_SET_ELEMENT_TEXT, TDE_CONTENT,
                         reinterpret_cast<LPARAM>(text.c_str()));
        }
        return S_OK;
    case TDN_BUTTON_CLICKED:
        // 用户取消：对话框关闭后由调用方 cancel() 停止令牌。
        return S_OK;
    }
    return S_OK;
}

// 阻塞展示下载对话框；用户取消时请求停止后台下载。
void run_download_dialog(HWND hwnd, DownloadState *state,
                         fns::updater::AsyncDownload *task)
{
    TASKDIALOGCONFIG config = {};
    config.cbSize = sizeof(config);
    config.hwndParent = hwnd;
    config.dwFlags =
        TDF_ALLOW_DIALOG_CANCELLATION | TDF_CALLBACK_TIMER | TDF_POSITION_RELATIVE_TO_WINDOW
        | TDF_SHOW_PROGRESS_BAR;
    config.pszWindowTitle = L"Mote";
    config.pszMainIcon = TD_INFORMATION_ICON;
    config.pszMainInstruction = L"正在下载更新…";
    config.pszContent = L"正在连接更新服务器。";
    config.pfCallback = download_dialog_callback;
    config.lpCallbackData = reinterpret_cast<LONG_PTR>(state);
    TaskDialogIndirect(&config, nullptr, nullptr, nullptr);

    if (!state->finished.load())
        task->cancel();
}

std::wstring download_error_text(fns::updater::UpdateError code)
{
    using fns::updater::UpdateError;
    switch (code) {
    case UpdateError::Cancelled:
        return L"下载已取消";
    case UpdateError::HashMismatch:
        return L"更新包校验失败（SHA256 不一致），已删除下载内容。";
    case UpdateError::SizeMismatch:
        return L"更新包大小与清单不一致，已删除下载内容。";
    case UpdateError::IoError:
        return L"无法写入下载文件";
    case UpdateError::UnsupportedPlatform:
        return L"当前平台没有可用的网络实现";
    default:
        return L"下载更新包失败";
    }
}

// tar.exe（Windows 10+ 自带 bsdtar）解压绿色包
bool extract_zip(const std::filesystem::path &zip, const std::filesystem::path &dir)
{
    std::wstring command = L"tar.exe -xf \"" + zip.wstring() + L"\" -C \"" + dir.wstring() + L"\"";
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &startup, &process)) {
        return false;
    }
    WaitForSingleObject(process.hProcess, 60 * 1000);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code == 0;
}

// 在解压目录里找可执行文件：优先与当前进程同名，否则取第一个 .exe。
std::filesystem::path find_package_executable(const std::filesystem::path &root,
                                              const std::wstring &preferred_name)
{
    std::error_code ec;
    std::filesystem::path preferred;
    std::filesystem::path fallback;
    for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        const std::filesystem::path &path = it->path();
        if (path.extension() != L".exe")
            continue;
        if (preferred.empty()
            && CompareStringOrdinal(path.filename().c_str(), -1, preferred_name.c_str(), -1,
                                    TRUE)
                == CSTR_EQUAL) {
            preferred = path;
        }
        if (fallback.empty())
            fallback = path;
    }
    return preferred.empty() ? fallback : preferred;
}

std::filesystem::path current_executable_path()
{
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return {};
    return std::filesystem::path(path);
}

// 下载成功后复验清单签名（纵深防御）：判定链已在引擎里验过同一份 manifest_text。
bool reverify_manifest(const std::string &manifest_text, std::wstring *error)
{
    static const fns::updater::Keyring keyring = mote::makeUpdateKeyring();
    std::string reason;
    mote::VerifiedUpdateManifest verified;
    if (mote::verifyAndExtractUpdateManifestWithKeyring(manifest_text, keyring,
                                                        &verified, &reason)
        && !verified.payload.empty())
        return true;
    if (error)
        *error = L"更新清单验签失败，已放弃更新。";
    if (log_enabled())
        update_log("manifest verify failed: %s", reason.c_str());
    return false;
}

// 用户确认后：Fenestra 异步下载并校验 SHA256 → 复验清单 → Inno 静默安装 / 绿色包整树替换。
void begin_download(HWND hwnd, const UpdateTarget &target, const std::string &manifestText)
{
    if (g_is_dirty && g_is_dirty()) {
        MoteAlert(hwnd, L"请先保存", "文档有未保存的修改，保存后再更新。");
        return;
    }
    if (target.url.empty()) {
        MoteAlert(hwnd, L"检查更新失败", "更新清单缺少当前安装形态对应的更新包。");
        return;
    }
    if (target.sha256.empty()) {
        MoteAlert(hwnd, L"无法校验更新包", "更新清单缺少 SHA256，已取消下载。");
        return;
    }

    wchar_t temp[MAX_PATH] = {};
    if (GetTempPathW(MAX_PATH, temp) == 0) {
        MoteAlert(hwnd, L"下载失败", "无法定位临时目录。");
        return;
    }
    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::path(temp) / L"Mote-update";
    std::filesystem::create_directories(dir, ec);
    const std::filesystem::path dest = dir / url_file_name(utf8_to_wide(target.url));
    std::filesystem::remove(dest, ec);

    DownloadState state;
    state.expected_sha256 = target.sha256;
    state.manifest_text = manifestText;
    state.path = dest;
    if (target.size > 0)
        state.expected_size.store(target.size);

    if (log_enabled())
        update_log("download %s -> %s", target.url.c_str(),
                   wide_to_utf8(dest.wstring()).c_str());

    // Fenestra 只用到 http_：配置里的 manifest_url/state 与 mote v2 清单无关。
    fns::updater::UpdateConfig config;
    config.manifest_url = target.url;
    auto updater = std::make_unique<fns::updater::Updater>(
        std::move(config), fns::updater::make_system_http_client());

    fns::updater::UpdateInfo info;
    info.url = target.url;
    info.sha256_hex = target.sha256;
    info.size = target.size > 0 ? static_cast<std::uint64_t>(target.size) : 0;

    fns::updater::DownloadOptions options;
    options.max_attempts = 3;
    options.on_progress = [&state](std::uint64_t downloaded, std::uint64_t total) {
        state.written.store(static_cast<long long>(downloaded));
        if (total > 0)
            state.expected_size.store(static_cast<long long>(total));
    };
    options.on_complete = [&state](const fns::updater::DownloadResult &result) {
        if (result) {
            state.ok = true;
        } else {
            state.ok = false;
            state.error = download_error_text(result.error());
        }
        state.finished = true;
    };

    fns::updater::AsyncDownload task =
        updater->download_async(std::move(info), dest, std::move(options));
    run_download_dialog(hwnd, &state, &task);

    // 对话框已关闭：等待后台线程收尾（网络请求不可中断，取消在检查点生效）。
    const fns::updater::DownloadResult result = task.wait();
    if (!result) {
        if (result.error() == fns::updater::UpdateError::Cancelled) {
            if (log_enabled())
                update_log("download cancelled");
            return;
        }
        std::filesystem::remove(dest, ec);
        if (log_enabled())
            update_log("download failed: %s", wide_to_utf8(state.error).c_str());
        MoteAlert(hwnd, L"更新失败",
                  state.error.empty() ? "下载更新包失败。" : wide_to_utf8(state.error));
        return;
    }
    if (!state.ok) {
        std::filesystem::remove(dest, ec);
        MoteAlert(hwnd, L"更新失败",
                  state.error.empty() ? "下载更新包失败。" : wide_to_utf8(state.error));
        return;
    }

    if (!reverify_manifest(state.manifest_text, &state.error)) {
        std::filesystem::remove(dest, ec);
        MoteAlert(hwnd, L"更新失败", wide_to_utf8(state.error));
        return;
    }

    if (log_enabled())
        update_log("download ok bytes=%lld", state.written.load());

    if (target.installer) {
        // 实际安装器是 Inno Setup（mote.iss）：参数语义与旧壳一致。
        // runner 只负责拉起安装器并返回 0；安装完成后由 /RELAUNCH=1 重启。
        fns::updater::NsisOptions nsis_options;
        nsis_options.silent_args =
            "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CLOSEAPPLICATIONS /RELAUNCH=1";
        const std::wstring installer = dest.wstring();
        const std::wstring installer_args = utf8_to_wide(nsis_options.silent_args);
        nsis_options.runner = [installer, installer_args](const std::string &) -> int {
            const HINSTANCE launched =
                ShellExecuteW(nullptr, L"open", installer.c_str(), installer_args.c_str(),
                              nullptr, SW_SHOWNORMAL);
            return reinterpret_cast<INT_PTR>(launched) > 32 ? 0 : 1;
        };
        auto strategy = fns::updater::make_nsis_strategy(std::move(nsis_options));
        const auto applied = fns::updater::apply_update(dest, *strategy);
        if (!applied) {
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

    // 绿色包：解压到临时目录 → 整树替换当前安装目录 → 启动新版本。
    const std::filesystem::path extract_dir = dir / L"extracted";
    std::filesystem::remove_all(extract_dir, ec);
    std::filesystem::create_directories(extract_dir, ec);
    const std::filesystem::path current = current_executable_path();
    const std::wstring preferred_name =
        current.empty() ? L"Mote.exe" : current.filename().wstring();
    std::filesystem::path package_exe;
    bool applied_ok = false;
    std::filesystem::path install_root;
    if (extract_zip(dest, extract_dir)) {
        package_exe = find_package_executable(extract_dir, preferred_name);
        if (!package_exe.empty()) {
            install_root = current.parent_path();
            auto strategy = fns::updater::make_green_tree_strategy(install_root);
            applied_ok = static_cast<bool>(
                fns::updater::apply_update(package_exe.parent_path(), *strategy));
        }
    }

    if (applied_ok) {
        const std::filesystem::path relaunch = install_root / package_exe.filename();
        const HINSTANCE launched =
            ShellExecuteW(nullptr, L"open", relaunch.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(launched) <= 32) {
            MoteAlert(hwnd, L"更新已完成",
                      "新版本已就位，请手动启动：\n" + wide_to_utf8(relaunch.wstring()));
        }
        if (log_enabled())
            update_log("green tree applied, quitting");
        if (g_quit)
            g_quit();
        return;
    }

    // 回退：保持旧行为，让用户手动解压覆盖。
    MoteAlert(hwnd, L"更新包已下载",
              "已通过清单签名与 SHA256 校验：\n" + wide_to_utf8(dest.wstring())
                  + "\n\n将打开所在文件夹并退出 Mote，解压覆盖后重新打开即可。");
    const std::wstring args = L"/select,\"" + dest.wstring() + L"\"";
    ShellExecuteW(hwnd, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    if (g_quit)
        g_quit();
}
