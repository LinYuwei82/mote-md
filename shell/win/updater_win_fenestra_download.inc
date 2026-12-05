// Fenestra 下载准备、回调与等待结果处理。

struct FenestraDownloadLayout {
    std::filesystem::path dir;
    std::filesystem::path dest;
    std::error_code ec;
};

bool prepare_fenestra_download(HWND hwnd, const UpdateTarget &target,
                               FenestraDownloadLayout &layout)
{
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
    layout.dir = std::filesystem::path(temp) / L"Mote-update";
    std::filesystem::create_directories(layout.dir, layout.ec);
    layout.dest = layout.dir / url_file_name(utf8_to_wide(target.url));
    std::filesystem::remove(layout.dest, layout.ec);
    return true;
}

fns::updater::UpdateInfo fenestra_update_info(const UpdateTarget &target)
{
    fns::updater::UpdateInfo info;
    info.url = target.url;
    info.sha256_hex = target.sha256;
    info.size = target.size > 0 ? static_cast<std::uint64_t>(target.size) : 0;
    return info;
}

fns::updater::DownloadOptions fenestra_download_options(DownloadState *state)
{
    fns::updater::DownloadOptions options;
    options.max_attempts = 3;
    options.on_progress = [state](std::uint64_t downloaded, std::uint64_t total) {
        state->written.store(static_cast<long long>(downloaded));
        if (total > 0)
            state->expected_size.store(static_cast<long long>(total));
    };
    options.on_complete = [state](const fns::updater::DownloadResult &result) {
        state->ok = static_cast<bool>(result);
        if (!result)
            state->error = download_error_text(result.error());
        state->finished = true;
    };
    return options;
}

bool fenestra_download_succeeded(HWND hwnd, const std::filesystem::path &dest,
                                 const fns::updater::DownloadResult &result,
                                 DownloadState *state, std::error_code &ec)
{
    if (!result) {
        if (result.error() == fns::updater::UpdateError::Cancelled) {
            if (log_enabled())
                update_log("download cancelled");
            return false;
        }
        std::filesystem::remove(dest, ec);
        if (log_enabled())
            update_log("download failed: %s", wide_to_utf8(state->error).c_str());
        MoteAlert(hwnd, L"更新失败",
                  state->error.empty() ? "下载更新包失败。" : wide_to_utf8(state->error));
        return false;
    }
    if (!state->ok) {
        std::filesystem::remove(dest, ec);
        MoteAlert(hwnd, L"更新失败",
                  state->error.empty() ? "下载更新包失败。" : wide_to_utf8(state->error));
        return false;
    }
    if (!reverify_manifest(state->manifest_text, &state->error)) {
        std::filesystem::remove(dest, ec);
        MoteAlert(hwnd, L"更新失败", wide_to_utf8(state->error));
        return false;
    }
    return true;
}
