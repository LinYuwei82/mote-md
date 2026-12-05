// MoteUpdater 的引擎构建、定时检查、Fenestra 状态接口与 Sparkle 静音回调。
// 由 updater.mm 内联，保持 MoteUpdater 的原有 Objective-C 接口与 ivar 布局。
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
