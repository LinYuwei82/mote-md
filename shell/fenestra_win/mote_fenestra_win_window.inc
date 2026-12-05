Shell::Shell(App &app, std::size_t index, HWND hwnd, const std::string &pending_path)
    : app_(app)
    , index_(index)
    , hwnd_(hwnd)
{
    runtime_ = &app_.runtime();
    window_ = runtime_->window_at(index_);
    webview_ = runtime_->webview_at(index_);

    host_ = std::make_unique<Host>(*this, runtime_);
    controller_ = std::make_unique<mote::EditorController>(*host_);
    const std::string profile = env_string("USERPROFILE");
    if (!profile.empty())
        controller_->setReadAccessRoot(profile);

    if (webview_) {
        webview_->on_message([this](std::string_view text) { onRawMessage(text); });
    }
    SetWindowSubclass(hwnd_, &ShellSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));

    view_.dark = systemIsDark();
    applyTheme();
    updateTitle();

    if (!pending_path.empty())
        openPath(pending_path);
    else
        startBlank();
}

Shell::~Shell()
{
    if (webview_) {
        webview_->set_file_drop_handler({});
        webview_->on_message({});
    }
    controller_.reset();
    host_.reset();
    if (hwnd_ && IsWindow(hwnd_))
        RemoveWindowSubclass(hwnd_, &ShellSubclassProc, 1);
}

void Shell::show()
{
    if (!window_)
        return;
    window_->show();
    window_->focus();
    visible_ = true;
    activate();
}

void Shell::activate()
{
    // Fenestra 的单实例转发/外部激活可能直接 ShowWindow，不经过 Shell::show()；
    // WM_ACTIVATE 里把可见状态补回来，避免多窗口计数仍是隐藏。
    visible_ = true;
    app_.setActive(this);
    rebuildMenu();
}

void Shell::hideWindow()
{
    if (window_)
        window_->hide();
    visible_ = false;
    app_.onShellHidden(this);
}

bool Shell::dirty() const
{
    return controller_ && controller_->dirty();
}

std::string Shell::displayName() const
{
    return doc_.path.empty() ? std::string("未命名") : file_name(doc_.path);
}

void Shell::updateTitle()
{
    if (!window_)
        return;
    std::string title = displayName();
    if (dirty())
        title += "*";
    title += " - Mote";
    window_->set_title(title);
}

void Shell::evaluate(const std::string &script)
{
    if (webview_)
        webview_->eval(script);
}

void Shell::loadPageInternal(const std::string &base_dir)
{
    if (!webview_)
        return;
    const unsigned long long generation =
        controller_ ? controller_->pageGeneration() : 0;
    const bool blank = doc_.blank_load;
    doc_.blank_load = false;
    // 开发态：MOTE_DEV_URL 指向 Vite dev server；生产（未设置）仍走 WritePage。
    const std::wstring dev_url = DevPageUrl(base_dir, generation, blank);
    if (!dev_url.empty()) {
        mote::perfMark("fenestra_win:navigate");
        LogLine("NATIVE navigate dev gen=" + std::to_string(generation)
                + " blank=" + (blank ? "1" : "0") + " dir=" + base_dir
                + " url=" + wide_to_utf8(dev_url));
        if (!webview_->load_url(wide_to_utf8(dev_url)))
            LogLine("NATIVE load_url failed");
        return;
    }
    const std::wstring url = WritePage(base_dir, generation, blank, static_cast<int>(index_));
    if (url.empty()) {
        showStatus("页面生成失败：请确认发布包内的 web 目录完整");
        return;
    }
    mote::perfMark("fenestra_win:navigate");
    LogLine("NATIVE navigate gen=" + std::to_string(generation)
            + " blank=" + (blank ? "1" : "0") + " dir=" + base_dir);
    if (!webview_->load_url(wide_to_utf8(url)))
        LogLine("NATIVE load_url failed");
}

void Shell::injectMarkdown(const std::string &text)
{
    if (!webview_) {
        // core 在 ready 前会缓存正文，等 ready 后重走这里。
        return;
    }
    const std::string quoted = mote::quoteJson(text);
    if (quoted.size() <= kScriptBudget) {
        mote::perfMark("fenestra_win:inject_script");
        webview_->eval(mote::js::setMarkdown(text));
        return;
    }

    const std::string payload = "{\"__mote\":\"setMarkdown\",\"text\":" + quoted + "}";
    if (payload.size() <= kMessageBudget) {
        mote::perfMark("fenestra_win:inject_message");
        webview_->post_text(payload);
        return;
    }

    mote::perfMark("fenestra_win:inject_chunks");
    webview_->eval("window.__moteInject=[];");
    for (const std::string &chunk : mote::splitUtf8ByBudget(text, kScriptBudget))
        webview_->eval("window.__moteInject.push(" + mote::quoteJson(chunk) + ");");
    webview_->eval("(function(){var t=(window.__moteInject||[]).join('');"
                   "window.__moteInject=[];window.mote&&window.mote.setMarkdown(t);})();");
}

void Shell::onRawMessage(std::string_view text)
{
    constexpr std::string_view prefix = "mote:";
    if (!text.starts_with(prefix))
        return;
    std::string_view rest = text.substr(prefix.size());
    const size_t colon = rest.find(':');
    if (colon == std::string_view::npos)
        return;
    unsigned long long generation = 0;
    {
        const std::string digits(rest.substr(0, colon));
        try {
            generation = std::stoull(digits);
        } catch (...) {
            return;
        }
    }
    if (controller_ && generation != controller_->pageGeneration()) {
        if (!env_string("MOTE_KEYLOG").empty())
            LogLine("NATIVE drop stale message gen=" + std::to_string(generation)
                    + " expected=" + std::to_string(controller_->pageGeneration()));
        return;
    }
    if (controller_)
        controller_->handleMessage(rest.substr(colon + 1));
}

void Shell::resizeContent()
{
    if (!webview_ || !hwnd_)
        return;
    RECT client = {};
    GetClientRect(hwnd_, &client);
    // 与旧壳一致：WebView2 Bounds 使用客户区物理像素。
    webview_->resize(client.right - client.left, client.bottom - client.top);
}

void Shell::pageBecameReady()
{
    mote::perfMark("fenestra_win:page_ready_cb");
    if (controller_)
        LogLine("NATIVE ready gen=" + std::to_string(controller_->pageGeneration()));

    if (webview_) {
        webview_->eval(mote::js::enableStatusBar("win"));
        webview_->focus_webview();
        resizeContent();
        if (!drop_registered_) {
            const auto status = webview_->set_file_drop_handler(
                [this](std::vector<std::string> paths) { onNativeDrop(paths); });
            drop_registered_ = status == fns::kernel::Status::Ok;
            if (!drop_registered_)
                LogLine("NATIVE drop target unavailable");
        }
    }

    if (!pending_status_.empty()) {
        const std::string status = pending_status_;
        pending_status_.clear();
        showStatus(status);
    }
    updateTitle();
    rebuildMenu();

    static bool startup_command_scheduled = false;
    static bool open2_scheduled = false;
    static bool diagnostics_started = false;
    if (!startup_command_scheduled && !env_string("MOTE_COMMAND").empty()) {
        startup_command_scheduled = true;
        SetTimer(hwnd_, kStartupCommandTimer, 700, nullptr);
    }
    if (!open2_scheduled && !env_string("MOTE_OPEN2").empty()) {
        open2_scheduled = true;
        SetTimer(hwnd_, kOpen2Timer, 600, nullptr);
    }
    if (!diagnostics_started) {
        diagnostics_started = true;
        if (!env_string("MOTE_EVAL").empty()) {
            const std::string raw = env_string("MOTE_EVAL_DELAY");
            const double delay = !raw.empty() ? std::atof(raw.c_str()) : 700.0;
            SetTimer(hwnd_, kEvalTimer, static_cast<UINT>(delay < 0 ? 0 : delay), nullptr);
        }
        const std::string paths = env_string("MOTE_DROP");
        if (!paths.empty()) {
            size_t start = 0;
            while (start <= paths.size()) {
                const size_t end = paths.find(';', start);
                const std::string item = paths.substr(
                    start, end == std::string::npos ? std::string::npos : end - start);
                if (!item.empty())
                    drop_probe_paths_.push_back(item);
                if (end == std::string::npos)
                    break;
                start = end + 1;
            }
            if (!drop_probe_paths_.empty())
                SetTimer(hwnd_, kDropProbeTimer, 900, nullptr);
        }
    }
}

void Shell::applyViewState(const mote::ViewState &state)
{
    view_.toc = state.toc;
    view_.source = state.source;
    rebuildMenu();
    if (!env_string("MOTE_KEYLOG").empty())
        LogLine("NATIVE view toc=" + std::to_string(state.toc ? 1 : 0)
                + " source=" + std::to_string(state.source ? 1 : 0)
                + " zoom=" + std::to_string(state.zoom));
    if (std::abs(state.zoom - view_.last_zoom) > 0.001) {
        view_.last_zoom = state.zoom;
        showStatus("缩放：" + std::to_string(
            static_cast<int>(std::lround(state.zoom * 100))) + "%");
    }
}

void Shell::rebuildMenu()
{
    MenuState state;
    state.toc = view_.toc;
    state.source = view_.source;
    state.dark = view_.dark;
    state.follow_system = view_.follow_system;
    state.recent = recent_files().list();
    const auto menu = BuildMenu(state);
    const bool ok = runtime_->set_menu_bar(menu);
    const std::string invalid = fns::kernel::validate_menu(menu);
    LogLine(std::string("NATIVE menu ok=") + (ok ? "1" : "0") + " top="
            + std::to_string(menu.size()) + " invalid=" + invalid);
}
