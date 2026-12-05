// Fenestra 专用：清单复验、下载进度、zip 替换与重启。由 updater.mm 在匿名
// namespace 中内联；依赖 MacHttpClient、ShellLog 和 ToStr/FromStr。
#if defined(MOTE_FENESTRA_UPDATER)
// Fenestra 错误码 → 中文原因（引擎只展示 error 文本）
std::string UpdateErrorText(fns::updater::UpdateError code)
{
    switch (code) {
    case fns::updater::UpdateError::Network:
        return "网络请求失败";
    case fns::updater::UpdateError::HttpStatus:
        return "服务器返回非 200 状态";
    case fns::updater::UpdateError::UnsupportedPlatform:
        return "当前平台没有可用的网络实现";
    case fns::updater::UpdateError::HashMismatch:
        return "更新包 SHA256 校验失败，已放弃安装";
    case fns::updater::UpdateError::SizeMismatch:
        return "更新包大小与清单不一致，已放弃安装";
    case fns::updater::UpdateError::IoError:
        return "无法写入或替换更新文件";
    case fns::updater::UpdateError::ApplyUnsupported:
        return "当前运行位置不允许替换应用";
    case fns::updater::UpdateError::Cancelled:
        return "更新已取消";
    default:
        return "拉取或下载更新失败";
    }
}

bool VerifyManifestForInstall(const std::string &manifestText, std::string *error)
{
    static const fns::updater::Keyring keyring = mote::makeUpdateKeyring();
    mote::VerifiedUpdateManifest verified;
    return mote::verifyAndExtractUpdateManifestWithKeyring(manifestText, keyring,
                                                           &verified, error)
        && !verified.payload.empty();
}

bool HasUnsavedDocuments()
{
    for (NSWindow *window in NSApp.windows) {
        if (window.documentEdited)
            return true;
    }
    return false;
}

void ShowFenestraUpdateError(const std::string &title, const std::string &body)
{
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = ToStr(title);
    alert.informativeText = ToStr(body);
    [alert addButtonWithTitle:@"好"];
    [NSApp activateIgnoringOtherApps:YES];
    [alert runModal];
}

struct MacDownloadState {
    std::atomic<long long> written{0};
    std::atomic<long long> expected{0};
    std::atomic<bool> finished{false};
};

void RunDownloadProgressDialog(fns::updater::AsyncDownload *task, MacDownloadState *state)
{
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = @"正在下载 Mote 更新…";
    alert.informativeText = @"下载完成后将校验并自动替换、重启 Mote。";
    [alert addButtonWithTitle:@"取消"];

    NSProgressIndicator *bar = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(0, 0, 280, 18)];
    bar.minValue = 0;
    bar.maxValue = 100;
    bar.indeterminate = state->expected.load() <= 0;
    if (bar.indeterminate)
        [bar startAnimation:nil];
    alert.accessoryView = bar;
    [NSApp activateIgnoringOtherApps:YES];

    NSTimer *timer = [NSTimer timerWithTimeInterval:0.1 repeats:YES block:^(NSTimer *) {
        const long long expected = state->expected.load();
        if (expected > 0 && bar.indeterminate) {
            [bar stopAnimation:nil];
            bar.indeterminate = NO;
        }
        if (expected > 0) {
            bar.doubleValue = MIN(100.0, state->written.load() * 100.0 / expected);
            alert.informativeText = [NSString stringWithFormat:@"已下载 %lld / %lld 字节",
                                     state->written.load(), expected];
        } else {
            alert.informativeText = [NSString stringWithFormat:@"已下载 %lld 字节",
                                     state->written.load()];
        }
        if (state->finished.load())
            [NSApp stopModalWithCode:NSAlertFirstButtonReturn];
    }];
    [[NSRunLoop mainRunLoop] addTimer:timer forMode:NSModalPanelRunLoopMode];
    [alert runModal];
    [timer invalidate];
    if (!state->finished.load())
        task->cancel();
}

bool DownloadFenestraZip(fns::updater::Updater &updater,
                         const mote::UpdateManifest &manifest,
                         const std::filesystem::path &package)
{
    fns::updater::UpdateInfo info;
    info.url = manifest.macos_zip.url;
    info.sha256_hex = manifest.macos_zip.sha256;
    info.size = manifest.macos_zip.size > 0
        ? static_cast<std::uint64_t>(manifest.macos_zip.size) : 0;

    MacDownloadState state;
    state.expected.store(manifest.macos_zip.size);
    fns::updater::DownloadOptions options;
    options.max_attempts = 3;
    options.on_progress = [&state](std::uint64_t downloaded, std::uint64_t total) {
        state.written.store(static_cast<long long>(downloaded));
        if (total > 0)
            state.expected.store(static_cast<long long>(total));
    };
    options.on_complete = [&state](const fns::updater::DownloadResult &) {
        state.finished.store(true);
    };

    ShellLog("download app zip version=%s url=%s", manifest.version.c_str(),
             manifest.macos_zip.url.c_str());
    fns::updater::AsyncDownload task =
        updater.download_async(std::move(info), package, std::move(options));
    RunDownloadProgressDialog(&task, &state);
    const fns::updater::DownloadResult downloaded = task.wait();
    if (downloaded)
        return true;
    const std::string reason = UpdateErrorText(downloaded.error());
    if (downloaded.error() != fns::updater::UpdateError::Cancelled)
        ShowFenestraUpdateError("更新失败", reason);
    return false;
}

void ReplaceFenestraApp(const std::filesystem::path &package)
{
    // execv 不经普通退出流程，因此这里再次确认没有脏窗口。
    const std::string executable = FromStr(NSBundle.mainBundle.executablePath);
    auto strategy = fns::updater::make_app_bundle_strategy();
    const auto applied = fns::updater::apply_update(package, *strategy);
    if (!applied) {
        ShowFenestraUpdateError(
            "替换应用失败",
            UpdateErrorText(applied.error()) + "\n\n更新包保留在：" + package.string()
                + "\n请从官网下载 DMG 手动安装。");
        return;
    }

    ShellLog("app bundle swapped, relaunching %s", executable.c_str());
    if (!fns::updater::relaunch(executable)) {
        ShowFenestraUpdateError("更新已就位",
                                "新版本已替换完成，但自动重启失败。请退出并重新打开 Mote。");
    }
}

void InstallFenestraZip(const mote::UpdateManifest &manifest,
                        const std::string &manifestText)
{
    if (manifest.macos_zip.url.empty() || manifest.macos_zip.sha256.size() != 64) {
        ShowFenestraUpdateError("无法自动更新",
                                "清单缺少 macOS zip 或完整 SHA256。请从官网下载 DMG 手动安装。");
        return;
    }
    if (HasUnsavedDocuments()) {
        ShowFenestraUpdateError("请先保存文档",
                                "更新会退出并替换 Mote；请先保存所有未保存的文档，再检查更新。");
        return;
    }

    NSArray *cachePaths = NSSearchPathForDirectoriesInDomains(
        NSCachesDirectory, NSUserDomainMask, YES);
    if (cachePaths.count == 0) {
        ShowFenestraUpdateError("更新失败", "无法定位用户缓存目录。");
        return;
    }
    std::error_code ec;
    const std::filesystem::path dir =
        std::filesystem::path(FromStr(cachePaths.firstObject)) / "Mote" / "updates";
    std::filesystem::create_directories(dir, ec);
    const std::filesystem::path package = dir / ("mote-" + manifest.version + ".zip");
    std::filesystem::remove(package, ec);

    fns::updater::UpdateConfig config;
    config.manifest_url = manifest.macos_zip.url;
    auto updater = std::make_unique<fns::updater::Updater>(
        std::move(config), std::make_unique<MacHttpClient>());
    if (!DownloadFenestraZip(*updater, manifest, package))
        return;

    std::string verifyError;
    if (!VerifyManifestForInstall(manifestText, &verifyError)) {
        std::filesystem::remove(package, ec);
        ShellLog("manifest reverify failed: %s", verifyError.c_str());
        ShowFenestraUpdateError("更新失败", "更新清单复验失败，已放弃安装。");
        return;
    }
    if (HasUnsavedDocuments()) {
        ShowFenestraUpdateError("请先保存文档",
                                "下载期间出现了未保存的修改。请先保存，再重新检查更新；已下载包会在下次重试时复用。");
        return;
    }

    ReplaceFenestraApp(package);
}
#endif
