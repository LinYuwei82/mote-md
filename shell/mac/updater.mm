#import "updater.h"

// macOS 更新适配器：只实现「网络 / 持久化 / 原生弹窗 / 安装入口」四件事，
// 状态机（时机、节流、验签→解析→判定、跳过规则、文案）全部在 mote::UpdateEngine，
// 与 Windows 共用同一份，见 modules/update/include/mote/update_engine.h。
// 旧 Mote 壳由 Sparkle 安装；MoteFenestra 不链接 Sparkle，使用 v2 zip 与
// Fenestra ApplyStrategy 交换 .app 后重启。

#include "mote/update_engine.h"

#if defined(MOTE_FENESTRA_UPDATER)
#include "fns/updater/apply.h"
#include "fns/updater/http.h"
#include "fns/updater/keyring.h"
#include "fns/updater/updater.h"
#include "mote/update_fenestra.h"
#ifndef MOTE_UPDATE_MANIFEST_URL
#define MOTE_UPDATE_MANIFEST_URL \
    "https://dl.xiaotu.online/mote/updates/stable/manifest.json"
#endif
#endif

#include <dispatch/dispatch.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

const NSTimeInterval kRequestTimeout = 30.0;

#if defined(MOTE_FENESTRA_UPDATER)
// Fenestra 的系统 HTTP 目前只有 Windows 实现；macOS 在 Mote 内用 NSURLSession 补齐。
// get_stream 在 updater 的后台下载线程调用，不能用 main runloop 等待回调。
struct MacStreamState {
    const fns::updater::HttpChunkSink *sink = nullptr;
    std::stop_token stop;
    dispatch_semaphore_t done = nullptr;
    fns::updater::UpdateError error = fns::updater::UpdateError::None;
};

@interface MacStreamSessionDelegate : NSObject <NSURLSessionDataDelegate>
- (instancetype)initWithState:(MacStreamState *)state;
@end

@implementation MacStreamSessionDelegate {
    MacStreamState *_state;
}

- (instancetype)initWithState:(MacStreamState *)state
{
    self = [super init];
    if (self)
        _state = state;
    return self;
}

- (void)URLSession:(NSURLSession *)session
              dataTask:(NSURLSessionDataTask *)dataTask
    didReceiveResponse:(NSURLResponse *)response
     completionHandler:(void (^)(NSURLSessionResponseDisposition))completionHandler
{
    const int status = static_cast<int>([(NSHTTPURLResponse *)response statusCode]);
    if (status == 200) {
        completionHandler(NSURLSessionResponseAllow);
    } else {
        _state->error = fns::updater::UpdateError::HttpStatus;
        completionHandler(NSURLSessionResponseCancel);
    }
}

- (void)URLSession:(NSURLSession *)session
         dataTask:(NSURLSessionDataTask *)dataTask
           didReceiveData:(NSData *)data
{
    if (_state->stop.stop_requested() || _state->error != fns::updater::UpdateError::None) {
        _state->error = fns::updater::UpdateError::Cancelled;
        [dataTask cancel];
        return;
    }
    const std::span<const std::byte> bytes(
        static_cast<const std::byte *>(data.bytes), data.length);
    if (!(*_state->sink)(bytes)) {
        _state->error = fns::updater::UpdateError::Cancelled;
        [dataTask cancel];
    }
}

- (void)URLSession:(NSURLSession *)session
                    task:(NSURLSessionTask *)task
    didCompleteWithError:(NSError *)nsError
{
    if (_state->error == fns::updater::UpdateError::None && nsError) {
        _state->error = nsError.code == NSURLErrorCancelled
            ? fns::updater::UpdateError::Cancelled
            : fns::updater::UpdateError::Network;
    }
    dispatch_semaphore_signal(_state->done);
}
@end

class MacHttpClient final : public fns::updater::HttpClient {
public:
    std::expected<fns::updater::HttpResponse, fns::updater::UpdateError> get(
        std::string_view url) override
    {
        __block fns::updater::HttpResponse response;
        __block fns::updater::UpdateError error = fns::updater::UpdateError::Network;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        NSURL *nsUrl = [NSURL URLWithString:
            [NSString stringWithUTF8String:std::string(url).c_str()]];
        if (!nsUrl)
            return std::unexpected(fns::updater::UpdateError::InvalidManifest);

        NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:nsUrl];
        request.timeoutInterval = kRequestTimeout;
        request.cachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
        NSURLSessionDataTask *task = [[NSURLSession sharedSession]
            dataTaskWithRequest:request
            completionHandler:^(NSData *data, NSURLResponse *urlResponse, NSError *nsError) {
                if (nsError) {
                    error = nsError.code == NSURLErrorCancelled
                        ? fns::updater::UpdateError::Cancelled
                        : fns::updater::UpdateError::Network;
                } else {
                    response.status = static_cast<int>(
                        [(NSHTTPURLResponse *)urlResponse statusCode]);
                    if (response.status == 200 && data) {
                        response.body.assign(static_cast<const char *>(data.bytes), data.length);
                        error = fns::updater::UpdateError::None;
                    } else {
                        error = fns::updater::UpdateError::HttpStatus;
                    }
                }
                dispatch_semaphore_signal(done);
            }];
        [task resume];
        dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
        if (error != fns::updater::UpdateError::None)
            return std::unexpected(error);
        return response;
    }

    std::expected<void, fns::updater::UpdateError> get_stream(
        std::string_view url, const fns::updater::HttpChunkSink &sink,
        std::stop_token stop) override
    {
        NSURL *nsUrl = [NSURL URLWithString:
            [NSString stringWithUTF8String:std::string(url).c_str()]];
        if (!nsUrl)
            return std::unexpected(fns::updater::UpdateError::InvalidManifest);
        if (stop.stop_requested())
            return std::unexpected(fns::updater::UpdateError::Cancelled);

        MacStreamState state;
        state.sink = &sink;
        state.stop = stop;
        state.done = dispatch_semaphore_create(0);
        NSURLSessionConfiguration *config =
            [NSURLSessionConfiguration defaultSessionConfiguration];
        config.timeoutIntervalForRequest = kRequestTimeout;
        MacStreamSessionDelegate *delegate =
            [[MacStreamSessionDelegate alloc] initWithState:&state];
        NSURLSession *session = [NSURLSession sessionWithConfiguration:config
                                                             delegate:delegate
                                                        delegateQueue:nil];
        NSURLSessionDataTask *task = [session dataTaskWithURL:nsUrl];
        std::stop_callback cancelOnStop(stop, [task] { [task cancel]; });
        [task resume];
        dispatch_semaphore_wait(state.done, DISPATCH_TIME_FOREVER);
        [session finishTasksAndInvalidate];
        if (state.error != fns::updater::UpdateError::None)
            return std::unexpected(state.error);
        return {};
    }
};
#endif

#if defined(MOTE_FENESTRA_UPDATER)
// Fenestra 壳明确不使用 Sparkle，即使机器上存在其头文件也不引入。
#define MOTE_HAS_SPARKLE 0
#elif __has_include(<Sparkle/Sparkle.h>)
#import <Sparkle/Sparkle.h>
#define MOTE_HAS_SPARKLE 1
#else
#define MOTE_HAS_SPARKLE 0
#endif

namespace {

const NSTimeInterval kStartupDelay = 10.0;
const NSTimeInterval kCheckInterval = 24 * 60 * 60;

// 沿用旧版 NSUserDefaults 键名，升级后不丢「稍后」记录与灰度分桶标识
NSString *const kLastCheckAtKey = @"MoteLastUpdateCheckAt";
NSString *const kSkippedVersionKey = @"MoteSkippedUpdateVersion";
NSString *const kInstallIdKey = @"MoteInstallId";

bool LogEnabled() { return std::getenv("MOTE_KEYLOG") != nullptr; }

void EngineLog(const std::string &line)
{
    if (LogEnabled())
        std::fprintf(stderr, "%s\n", line.c_str());
}

void ShellLog(const char *format, ...) __attribute__((format(printf, 1, 2)));
void ShellLog(const char *format, ...)
{
    if (!LogEnabled())
        return;
    va_list args;
    va_start(args, format);
    std::fprintf(stderr, "NATIVE update ");
    std::vfprintf(stderr, format, args);
    std::fprintf(stderr, "\n");
    va_end(args);
}

NSString *ToStr(const std::string &text)
{
    return [NSString stringWithUTF8String:text.c_str()] ?: @"";
}
std::string FromStr(NSString *text) { return text ? std::string(text.UTF8String) : std::string(); }

// ---- 四个平台适配器 ----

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
        updater->download_async(std::move(info), package, std::move(options));
    RunDownloadProgressDialog(&task, &state);
    const fns::updater::DownloadResult downloaded = task.wait();
    if (!downloaded) {
        const std::string reason = UpdateErrorText(downloaded.error());
        if (downloaded.error() != fns::updater::UpdateError::Cancelled)
            ShowFenestraUpdateError("更新失败", reason);
        return;
    }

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
#endif

class MacFetcher : public mote::ManifestFetcher {
public:
    void asyncGet(const std::string &url, Callback done) override
    {
#if defined(MOTE_FENESTRA_UPDATER)
        // MacHttpClient 的同步接口放到后台队列取回，再切回主线程交给引擎
        // （引擎要求 onManifest 在主线程）。
        std::shared_ptr<fns::updater::HttpClient> client =
            std::make_shared<MacHttpClient>();
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
          int status = 0;
          std::string body;
          std::string error;
          if (auto response = client->get(url)) {
              status = response->status;
              body = std::move(response->body);
          } else {
              error = UpdateErrorText(response.error());
          }
          dispatch_async(dispatch_get_main_queue(), ^{
            if (done)
                done(status, std::move(body), std::move(error));
          });
        });
#else
        NSURL *nsUrl = [NSURL URLWithString:ToStr(url)];
        if (!nsUrl) {
            if (done)
                done(0, "", "更新地址不合法");
            return;
        }
        NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:nsUrl];
        request.timeoutInterval = kRequestTimeout;
        request.cachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
        NSURLSessionDataTask *task = [NSURLSession.sharedSession
            dataTaskWithRequest:request
              completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
                const NSInteger status = [response isKindOfClass:NSHTTPURLResponse.class]
                    ? ((NSHTTPURLResponse *)response).statusCode
                    : 0;
                const std::string body(data ? (const char *)data.bytes : "",
                                       data ? data.length : 0);
                const std::string reason =
                    error ? FromStr(error.localizedDescription) : std::string();
                // 引擎要求结果回到主线程
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (done)
                        done((int)status, body, reason);
                });
              }];
        [task resume];
#endif
    }
};

class MacStore : public mote::SettingsStore {
public:
    std::string getString(const std::string &key) override
    {
        return FromStr([NSUserDefaults.standardUserDefaults stringForKey:DefaultKey(key)]);
    }
    void setString(const std::string &key, const std::string &value) override
    {
        [NSUserDefaults.standardUserDefaults setObject:ToStr(value) forKey:DefaultKey(key)];
    }
    void clearString(const std::string &key) override
    {
        [NSUserDefaults.standardUserDefaults removeObjectForKey:DefaultKey(key)];
    }
    std::string newInstallId() override { return FromStr(NSUUID.UUID.UUIDString); }

private:
    static NSString *DefaultKey(const std::string &key)
    {
        if (key == mote::update_keys::kLastCheckAt)
            return kLastCheckAtKey;
        if (key == mote::update_keys::kSkippedVersion)
            return kSkippedVersionKey;
        return ToStr("Mote" + key);
    }
};

class MacUi : public mote::UpdateUi {
public:
    void showAlert(const std::string &title, const std::string &body) override
    {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = ToStr(title);
        alert.informativeText = ToStr(body);
        alert.alertStyle = NSAlertStyleInformational;
        [alert addButtonWithTitle:@"好"];
        [NSApp activateIgnoringOtherApps:YES];
        [alert runModal];
    }

    Choice showPrompt(const mote::PromptSpec &spec) override
    {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = ToStr(spec.title);
        alert.informativeText = ToStr(spec.body);
        alert.alertStyle = spec.force ? NSAlertStyleCritical : NSAlertStyleInformational;
        [alert addButtonWithTitle:spec.force ? @"立即更新" : @"下载并安装"];
        if (spec.allow_later)
            [alert addButtonWithTitle:@"稍后"];

        if (!spec.notes_url.empty()) {
            NSURL *notesUrl = [NSURL URLWithString:ToStr(spec.notes_url)];
            if (notesUrl) {
                NSString *linkText = @"查看完整更新说明…";
                NSMutableAttributedString *attr =
                    [[NSMutableAttributedString alloc] initWithString:linkText];
                [attr addAttribute:NSLinkAttributeName value:notesUrl
                            range:NSMakeRange(0, linkText.length)];
                [attr addAttribute:NSFontAttributeName
                            value:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]
                            range:NSMakeRange(0, linkText.length)];
                NSTextField *link = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 240, 16)];
                [link setEditable:NO];
                [link setSelectable:YES];
                link.allowsEditingTextAttributes = YES;
                link.drawsBackground = NO;
                link.bordered = NO;
                link.attributedStringValue = attr;
                alert.accessoryView = link;
            }
        }

        [NSApp activateIgnoringOtherApps:YES];
        return [alert runModal] == NSAlertFirstButtonReturn ? Choice::Install : Choice::Later;
    }
};

class MacInstaller : public mote::PlatformInstaller {
public:
#if !defined(MOTE_FENESTRA_UPDATER)
    std::function<void()> triggerSparkle; // 仅旧 Mote 壳：由 MoteUpdater 注入
#endif

    bool preflight(std::string *title, std::string *body) override
    {
        // Sparkle 与 Fenestra bundle 交换都不能可靠处理 translocation。
        if ([NSBundle.mainBundle.bundlePath containsString:@"/AppTranslocation/"]) {
            *title = "需要先移动到“应用程序”";
            *body = "Mote 正在从系统临时位置运行，无法自动安装。\n\n"
                    "请退出 Mote，把它拖到“应用程序”文件夹，重新打开后再检查更新。";
            return false;
        }
        return true;
    }

    long long preferredArtifactSize(const mote::UpdateManifest &manifest) override
    {
#if defined(MOTE_FENESTRA_UPDATER)
        return manifest.macos_zip.size;
#else
        return manifest.dmg.size;
#endif
    }

    void install(const mote::UpdateManifest &manifest,
                 const std::string &manifestText) override
    {
#if defined(MOTE_FENESTRA_UPDATER)
        InstallFenestraZip(manifest, manifestText);
#elif MOTE_HAS_SPARKLE
        ShellLog("install via Sparkle version=%s", manifest.version.c_str());
        if (triggerSparkle)
            triggerSparkle();
#else
        ShellLog("Sparkle 未链接，退回浏览器下载 version=%s", manifest.version.c_str());
        NSString *url = ToStr(manifest.dmg.url);
        if (url.length > 0)
            [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:url]];
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = @"未安装 Sparkle";
        alert.informativeText = @"当前构建缺少 Sparkle.framework，已为你打开更新包下载地址，请手动安装。";
        [alert addButtonWithTitle:@"好"];
        [alert runModal];
#endif
    }
};

// 清单地址：MOTE_UPDATE_URL 覆盖（本地联调）。
// Fenestra 使用编译期 manifest URL；旧 Mote 壳继续从 SUFeedURL 推导同目录清单。
std::string ResolveManifestUrl()
{
    const char *overrideUrl = std::getenv("MOTE_UPDATE_URL");
    if (overrideUrl && *overrideUrl)
        return overrideUrl;
#if defined(MOTE_FENESTRA_UPDATER)
    return MOTE_UPDATE_MANIFEST_URL;
#else
    NSString *feed = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"SUFeedURL"];
    if (feed.length == 0)
        return std::string();
    NSURL *feedUrl = [NSURL URLWithString:feed];
    if (!feedUrl)
        return std::string();
    return FromStr([[feedUrl URLByDeletingLastPathComponent]
        URLByAppendingPathComponent:@"manifest.json"].absoluteString);
#endif
}

} // namespace

#if MOTE_HAS_SPARKLE
@interface MoteUpdater () <SPUUpdaterDelegate>
// 供前方 buildEngine 注入的安装回调调用；无 Sparkle 时声明、方法与调用
// 都由 MOTE_HAS_SPARKLE 排除。
- (SPUStandardUpdaterController *)sparkleController;
@end
#endif

@implementation MoteUpdater {
    BOOL _started;
    std::unique_ptr<MacFetcher> _fetcher;
    std::unique_ptr<MacStore> _store;
    std::unique_ptr<MacUi> _ui;
    std::unique_ptr<MacInstaller> _installer;
    std::unique_ptr<mote::UpdateEngine> _engine;
#if defined(MOTE_FENESTRA_UPDATER)
    void (^_fenestraCheckCompletion)(void);
#endif
#if MOTE_HAS_SPARKLE
    SPUStandardUpdaterController *_sparkleController;
#endif
}

+ (instancetype)sharedUpdater
{
    static MoteUpdater *shared;
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
      shared = [[MoteUpdater alloc] init];
    });
    return shared;
}

- (void)start
{
    if (_started)
        return;
    _started = YES;

    // 引擎构建挪到首次 tick（懒建已覆盖）：不占启动关键路径
    __weak MoteUpdater *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kStartupDelay * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
                     [weakSelf tick];
                   });
    [NSTimer scheduledTimerWithTimeInterval:kCheckInterval
                                    repeats:YES
                                      block:^(NSTimer *timer) {
                                        (void)timer;
                                        [weakSelf tick];
                                      }];
}

- (void)buildEngine
{
    _fetcher = std::make_unique<MacFetcher>();
    _store = std::make_unique<MacStore>();
    _ui = std::make_unique<MacUi>();
    _installer = std::make_unique<MacInstaller>();
#if MOTE_HAS_SPARKLE
    _installer->triggerSparkle = [self] {
        [[[self sparkleController] updater] checkForUpdates];
    };
#endif

    mote::UpdateEngineConfig config;
    config.platform = mote::UpdatePlatform::Macos;
    config.manifest_url = ResolveManifestUrl();
    NSString *version = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"CFBundleShortVersionString"];
    config.current_version = version.length > 0 ? version.UTF8String : "0.0.0";
    const NSOperatingSystemVersion os = NSProcessInfo.processInfo.operatingSystemVersion;
    config.current_os = [NSString stringWithFormat:@"%ld.%ld", (long)os.majorVersion,
                                                    (long)os.minorVersion].UTF8String;
    config.os_label = "macOS";
    config.current_build = MOTE_BUILD;
#if defined(MOTE_FENESTRA_UPDATER)
    config.prefer_macos_app_zip = true;
    config.install_note = "将下载并自动替换应用，完成后重新打开 Mote；未保存的文档需先保存。";
    // Fenestra 壳只登记 v2 清单密钥，不登记 Sparkle appcast 密钥。
    static const fns::updater::Keyring updateKeyring = mote::makeUpdateKeyring();
    config.verifier = [](const std::string &text, mote::VerifiedUpdateManifest *verified,
                         std::string *error) {
        return mote::verifyAndExtractUpdateManifestWithKeyring(text, updateKeyring,
                                                               verified, error);
    };
#else
    config.install_note = "安装过程会退出并重新打开 Mote。";
#endif
    _engine = std::make_unique<mote::UpdateEngine>(
        std::move(config), *_fetcher, *_store, *_ui, *_installer, EngineLog);
#if defined(MOTE_FENESTRA_UPDATER)
    __weak MoteUpdater *weakSelf = self;
    _engine->set_completion([weakSelf] {
        MoteUpdater *strong = weakSelf;
        if (strong && strong->_fenestraCheckCompletion)
            strong->_fenestraCheckCompletion();
    });
#endif
}

- (void)tick
{
    // 懒建：启动关键路径不构建引擎，首个 tick（启动后 10s）才建。
    // 缺这个判空就会在定时器首跳时空指针崩溃（1.0.27 回归）。
    if (!_engine)
        [self buildEngine];
    _engine->tick(std::time(nullptr));
}

- (void)checkForUpdatesFromMenu:(id)sender
{
    (void)sender;
    if (!_engine)
        [self buildEngine];
    _engine->checkNow(std::time(nullptr));
}

#if defined(MOTE_FENESTRA_UPDATER)
- (mote::UpdateCheckSnapshot)fenestraUpdateSnapshot
{
    if (!_engine)
        return mote::UpdateCheckSnapshot{};
    return _engine->status();
}

- (void)setFenestraCheckCompletionHandler:(void (^)(void))handler
{
    _fenestraCheckCompletion = [handler copy];
}
#endif

#if MOTE_HAS_SPARKLE
- (SPUStandardUpdaterController *)sparkleController
{
    if (_sparkleController == nil) {
        _sparkleController =
            [[SPUStandardUpdaterController alloc] initWithStartingUpdater:YES
                                                        updaterDelegate:self
                                                     userDriverDelegate:nil];
    }
    return _sparkleController;
}

// 更新 UI 由自研清单链路负责，Sparkle 的默认弹窗全部静音，
// 它只负责下载、验签与替换。
- (void)updater:(SPUUpdater *)updater didNotFindUpdate:(NSError *)error
{
    (void)updater;
    (void)error;
}

- (void)updaterUserDidCancel:(SPUUpdater *)updater error:(NSError *)error
{
    (void)updater;
    (void)error;
}

- (void)updater:(SPUUpdater *)updater
    didFinishUpdateCycleForUpdate:(SPUStandardUpdaterController *)updaterController
                            error:(NSError *)error
{
    (void)updater;
    (void)updaterController;
    (void)error;
}
#endif

@end
