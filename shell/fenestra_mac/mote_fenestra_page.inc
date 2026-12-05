#pragma mark - 脚本与页面

- (void)evaluateScript:(const std::string &)script
{
    _webview->eval(script);
}

- (void)loadPageInDirectory:(const std::string &)directory
{
    mote::perfMark("fenestra:loadpage_call");
    NSString *dir = directory.empty() ? @"" : [NSString stringWithUTF8String:directory.c_str()];
    // 开发态：MOTE_DEV_URL 指向 Vite dev server；生产（未设置）仍走 WritePage。
    NSString *dev = MoteFenestraDevPageUrl(dir ?: @"", _pageGeneration + 1, NO);
    if (dev) {
        ++_pageGeneration;
        if (KeyLogEnabled())
            std::fprintf(stderr, "NATIVE loadpage dev gen=%lu dir=%s\n",
                         (unsigned long)_pageGeneration, directory.c_str());
        _webview->load_url(dev.UTF8String);
        mote::perfMark("fenestra:navigate");
        return;
    }
    NSString *pagePath = MoteFenestraWritePage(dir ?: @"");
    if (!pagePath) {
        [self showStatus:@"页面生成失败"];
        return;
    }
    ++_pageGeneration;
    if (KeyLogEnabled())
        std::fprintf(stderr, "NATIVE loadpage gen=%lu dir=%s\n",
                     (unsigned long)_pageGeneration, directory.c_str());
    NSURLComponents *components = [NSURLComponents
        componentsWithURL:[NSURL fileURLWithPath:pagePath]
  resolvingAgainstBaseURL:NO];
    components.fragment = [NSString stringWithFormat:@"g%lu", (unsigned long)_pageGeneration];
    _webview->load_url(components.URL.absoluteString.UTF8String);
    mote::perfMark("fenestra:navigate");
}

- (void)handleScriptMessage:(NSDictionary *)body fragment:(NSString *)fragment
{
    // 页面代次防线：旧页面迟到的消息 fragment 对不上就丢弃。
    if (fragment.length > 0) {
        NSString *expected = [NSString stringWithFormat:@"g%lu",
                              (unsigned long)_pageGeneration];
        if (![fragment isEqualToString:expected]) {
            if (KeyLogEnabled())
                std::fprintf(stderr, "NATIVE drop stale message frag=%s expected=%s\n",
                             fragment.UTF8String, expected.UTF8String);
            return;
        }
    }
    NSData *data = [NSJSONSerialization dataWithJSONObject:body options:0 error:NULL];
    if (!data)
        return;
    const std::string json(static_cast<const char *>(data.bytes), data.length);
    _controller->handleMessage(json);
}

- (void)pageBecameReady
{
    mote::perfMark("fenestra:page_ready_cb");
    if (KeyLogEnabled())
        std::fprintf(stderr, "NATIVE ready gen=%llu\n",
                     (unsigned long long)_controller->pageGeneration());
    _webview->eval(mote::js::enableStatusBar("mac"));
    if (_lastStatus.length > 0)
        [self showStatus:_lastStatus];
    _webview->focus_webview();
    if (_webViewBridge)
        [_windowBridge makeFirstResponder:_webViewBridge];
    [self updateWindowTitle];
    [self updateMenuStates];

    const char *probe = std::getenv("MOTE_EVAL");
    if (probe && *probe) {
        _webview->eval_with_result(probe, [](const fns::kernel::EvalResult &result) {
            std::fprintf(stderr, "EVAL ok=%d value=%s error=%s\n", result.ok ? 1 : 0,
                         result.value.c_str(), result.error.c_str());
        });
    }
    [self runStartupCommandIfNeeded];
    [self runSecondOpenProbeIfNeeded];
}

- (void)runSecondOpenProbeIfNeeded
{
    // 诊断（MOTE_OPEN2=路径）：首屏就绪后再打开第二个文件，验证根内换目录
    // 走「只改 <base> + 注入正文」，不会重载页面（页面代次不增）。
    const char *open2 = std::getenv("MOTE_OPEN2");
    static BOOL open2Done = NO;
    if (!open2 || !*open2 || open2Done)
        return;
    open2Done = YES;
    NSString *target = [NSString stringWithUTF8String:open2];
    __weak MoteFenestraShell *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.6 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
                       [weakSelf openPath:target];
                   });
}

// 诊断用（MOTE_COMMAND=save 等）：无法用键盘自动化触发菜单时，页面就绪后
// 按命令表执行一次指定命令。
- (void)runStartupCommandIfNeeded
{
    static BOOL done = NO;
    if (done)
        return;
    const char *raw = std::getenv("MOTE_COMMAND");
    if (!raw || !*raw)
        return;
    done = YES;

    NSString *name = [[[NSString stringWithUTF8String:raw]
        stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]]
        lowercaseString];
    mote::CommandId command = [self startupCommandForName:name];
    if (command == mote::CommandId::Separator)
        return;

    __weak MoteFenestraShell *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.7 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
                       [weakSelf performCommand:command];
                   });
}

- (mote::CommandId)startupCommandForName:(NSString *)name
{
    const std::pair<const char *, mote::CommandId> table[] = {
        { "new", mote::CommandId::New },
        { "newwindow", mote::CommandId::NewWindow },
        { "open", mote::CommandId::Open },
        { "save", mote::CommandId::Save },
        { "saveas", mote::CommandId::SaveAs },
        { "exporthtml", mote::CommandId::ExportHtml },
        { "exportpdf", mote::CommandId::ExportPdf },
        { "toggletoc", mote::CommandId::ToggleToc },
        { "togglesource", mote::CommandId::ToggleSource },
        { "toggledark", mote::CommandId::ToggleDark },
        { "followsystem", mote::CommandId::FollowSystem },
        { "zoomin", mote::CommandId::ZoomIn },
        { "zoomout", mote::CommandId::ZoomOut },
        { "zoomreset", mote::CommandId::ZoomReset },
    };
    for (const auto &entry : table) {
        if ([name isEqualToString:[NSString stringWithUTF8String:entry.first]])
            return entry.second;
    }
    return mote::CommandId::Separator;
}

- (void)handleNativeDropPaths:(const std::vector<std::string> &)paths
{
    if (!_controller->acceptsNativeFileDrop(paths))
        return;
    const bool handled = _controller->handleNativeFileDrop(paths);
    if (KeyLogEnabled()) {
        for (const std::string &path : paths)
            std::fprintf(stderr, "NATIVE drop %s -> %d\n", path.c_str(), handled ? 1 : 0);
    }
}
