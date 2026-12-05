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
                // 服务器没给 Content-Length，保持 MB 口径
                text = L"已下载 "
                    + (written > 0 ? human_size(written) : L"0 MB");
            }
            SendMessageW(hwnd, TDM_SET_ELEMENT_TEXT, TDE_CONTENT,
                         reinterpret_cast<LPARAM>(text.c_str()));
        }
        return S_OK;
    case TDN_BUTTON_CLICKED:
        if (!state->finished.load())
            state->cancel = true;
        return S_OK;
    }
    return S_OK;
}

// 阻塞展示下载对话框，工作线程由调用方负责 join
void run_download_dialog(HWND hwnd, DownloadState *state, std::thread *worker)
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
        state->cancel = true;
    if (worker->joinable())
        worker->join();
}

#include "updater_win_flow_download.inc"

// 用户确认后：下载 → 复验清单签名（纵深防御）→ 校验 SHA256 → 安装版静默升级 / 绿色版交给用户解压
void begin_download(HWND hwnd, const UpdateTarget &target, const std::string &manifestText)
{
    std::error_code ec;
    std::filesystem::path dest;
    if (!prepare_legacy_download(hwnd, target, dest, ec))
        return;

    DownloadState state;
    state.expected_sha256 = target.sha256;
    state.manifest_text = manifestText;
    state.path = dest;
    DownloadState *raw = &state;

    if (log_enabled())
        update_log("download %s -> %s", target.url.c_str(),
                   wide_to_utf8(dest.wstring()).c_str());

    std::thread worker([url = utf8_to_wide(target.url), dest, raw] {
        run_legacy_download_worker(url, dest, raw);
    });
    run_download_dialog(hwnd, raw, &worker);

    if (!raw->ok) {
        show_legacy_download_failure(hwnd, dest, raw, ec);
        return;
    }

    if (log_enabled())
        update_log("download ok bytes=%lld", raw->written.load());
    finish_legacy_install(hwnd, dest, target.installer);
}

