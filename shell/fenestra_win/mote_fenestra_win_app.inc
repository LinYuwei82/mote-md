// ---- App ----

App::App(fns::kernel::Runtime &runtime) : runtime_(runtime)
{
    g_app = this;
}

App::~App()
{
    shells_.clear();
    by_window_.clear();
    if (g_app == this)
        g_app = nullptr;
}

Shell *App::createFirstShell(const std::string &pending_path)
{
    return createShellForIndex(0, pending_path);
}

Shell *App::createShellForIndex(std::size_t index, const std::string &pending_path)
{
    const HWND hwnd = findUnclaimedWindow();
    if (!hwnd) {
        LogLine("NATIVE no Fenestra window found for index " + std::to_string(index));
        return nullptr;
    }
    auto shell = std::make_unique<Shell>(*this, index, hwnd, pending_path);
    Shell *raw = shell.get();
    shells_.push_back(std::move(shell));
    by_window_[hwnd] = raw;
    return raw;
}

Shell *App::createWindow(const std::string &pending_path)
{
    fns::kernel::WindowOptions options;
    options.title = "Mote";
    options.width = kDefaultWidth;
    options.height = kDefaultHeight;
    if (!runtime_.create_window(options)) {
        LogLine("NATIVE create_window failed");
        return nullptr;
    }
    return createShellForIndex(runtime_.window_count() - 1, pending_path);
}

void App::openRequestedPath(const std::string &path)
{
    if (path.empty())
        return;
    const std::string resolved = canonical_path(path);
    for (const auto &shell : shells_) {
        if (shell->isShowingPath(resolved)) {
            shell->show();
            return;
        }
    }
    if (Shell *shell = createWindow(resolved))
        shell->show();
    else
        MoteAlert(activeShell() ? activeShell()->hwnd() : nullptr, L"打开失败",
                  "无法打开：\n" + path);
}

void App::onMenuCommand(std::string_view id)
{
    Shell *shell = activeShell();
    if (!shell)
        return;
    const std::string command(id);
    if (command == "app.exit") {
        requestQuit(nullptr);
        return;
    }
    if (command == "app.about") {
        // 框架关于页（AboutOptions 注入，见 main.cpp）：已开则复用聚焦。
        runtime().show_about_window();
        return;
    }
    if (command == "app.checkUpdate") {
        mote::win::check_for_updates_now(shell->hwnd());
        return;
    }
    if (command == "recent.clear") {
        recent_files().clear();
        shell->rebuildMenu();
        return;
    }
    if (command.rfind("recent:", 0) == 0) {
        const int index = std::atoi(command.c_str() + 7);
        const auto list = recent_files().list();
        if (index >= 0 && static_cast<std::size_t>(index) < list.size())
            openRequestedPath(list[static_cast<std::size_t>(index)]);
        return;
    }
    const int tag = std::atoi(command.c_str());
    if (tag > 0)
        shell->performCommand(static_cast<mote::CommandId>(tag));
}

void App::onForwardedArgs(std::string_view json)
{
    mote::JsonValue parsed;
    if (!mote::parseJson(json, parsed) || !parsed.isArray())
        return;
    for (const auto &value : parsed.asArray()) {
        if (!value.isString())
            continue;
        const std::string arg = value.asString();
        if (arg.empty() || arg[0] == '-')
            continue;
        openRequestedPath(arg);
    }
}

Shell *App::activeShell()
{
    if (active_)
        return active_;
    for (const auto &shell : shells_) {
        if (shell->visible())
            return shell.get();
    }
    return shells_.empty() ? nullptr : shells_.front().get();
}

Shell *App::shellForWindow(HWND hwnd)
{
    const auto it = by_window_.find(hwnd);
    return it == by_window_.end() ? nullptr : it->second;
}

void App::setActive(Shell *shell)
{
    if (shell)
        active_ = shell;
}

void App::onShellHidden(Shell *shell)
{
    if (active_ != shell)
        return;
    active_ = nullptr;
    for (const auto &candidate : shells_) {
        if (candidate.get() != shell && candidate->visible()) {
            active_ = candidate.get();
            break;
        }
    }
}

void App::requestQuit(Shell *skip)
{
    if (quitting_)
        return;
    for (const auto &shell : shells_) {
        if (shell.get() == skip || !shell->visible())
            continue;
        if (!shell->dirty())
            continue;
        if (!shell->confirmQuit())
            return;
    }
    quitting_ = true;
    runtime_.quit();
}

std::size_t App::visibleShellCount() const
{
    std::size_t count = 0;
    for (const auto &shell : shells_) {
        if (shell->visible())
            ++count;
    }
    return count;
}

void App::startUpdater()
{
    mote::win::set_update_hooks(
        [this] {
            Shell *shell = activeShell();
            return shell && shell->dirty();
        },
        [this] { requestQuit(nullptr); });
    for (const auto &shell : shells_) {
        if (shell->visible()) {
            updater_hwnd_ = shell->hwnd();
            break;
        }
    }
    if (!updater_hwnd_ && !shells_.empty())
        updater_hwnd_ = shells_.front()->hwnd();
    if (updater_hwnd_)
        mote::win::start_update_checker(updater_hwnd_);
}

bool App::handleUpdaterMessage(HWND hwnd, LPARAM lparam)
{
    return mote::win::handle_update_message(hwnd, lparam);
}

HWND App::findUnclaimedWindow()
{
    struct Context {
        const std::unordered_map<HWND, Shell *> *map;
        HWND found;
    };
    Context context{&by_window_, nullptr};
    EnumWindows(
        [](HWND hwnd, LPARAM lparam) -> BOOL {
            wchar_t cls[64] = {};
            if (GetClassNameW(hwnd, cls, 64) == 0)
                return TRUE;
            if (wcscmp(cls, kFenestraWindowClass) != 0)
                return TRUE;
            auto *ctx = reinterpret_cast<Context *>(lparam);
            if (ctx->map->find(hwnd) == ctx->map->end()) {
                ctx->found = hwnd;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&context));
    return context.found;
}
