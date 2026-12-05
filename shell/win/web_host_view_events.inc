namespace {

// on_controller_created 的初始化与事件注册。回调副本包含共享存活标记、
// 实时页面代次指针和构造时固定的 std::function；alive_ 用于阻止失效回调。

struct WebHostEventCallbacks {
    std::shared_ptr<bool> alive;
    const unsigned *generation = nullptr;
    std::function<void(std::string_view)> message;
    std::function<void()> page_loaded;
    std::function<void()> load_failed;
    std::function<bool(UINT, WORD)> accelerator;
};

void prepare_webview_controller(Microsoft::WRL::ComPtr<ICoreWebView2Controller> &controller,
                                HWND parent)
{
    // 关掉 WebView2 自带的 HTML5 外部拖放：开着时 Chromium 会占用子窗口的
    // IDropTarget，宿主注册的文件拖放收不到 Drop（拖进来毫无反应）。
    // 编辑器页面本身不需要 HTML5 拖放，文件拖放统一走 shell/win/drop_target。
    Microsoft::WRL::ComPtr<ICoreWebView2Controller4> controller4;
    if (SUCCEEDED(controller.As(&controller4)) && controller4)
        controller4->put_AllowExternalDrop(FALSE);

    RECT bounds = {};
    GetClientRect(parent, &bounds);
    controller->put_Bounds(bounds);
}

void prepare_webview_settings(ICoreWebView2 *webview)
{
    // Chromium 自带的浏览器快捷键会先于 AcceleratorKeyPressed 吃掉部分组合键
    // （典型是 Ctrl+Shift+S），让外壳的菜单快捷键无法触发。页面自己处理了
    // Ctrl+S/O/Z/Y，查找条等也在页面里实现，关掉这批内部快捷键不会丢功能。
    Microsoft::WRL::ComPtr<ICoreWebView2Settings> settings;
    Microsoft::WRL::ComPtr<ICoreWebView2Settings3> settings3;
    if (SUCCEEDED(webview->get_Settings(&settings)) && settings
        && SUCCEEDED(settings.As(&settings3)) && settings3)
        settings3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
}

bool web_source_matches_generation(const std::wstring &source, unsigned generation)
{
    const size_t hash = source.find_last_of(L'#');
    // 没有 fragment 时无法判断代次，直接放行；带 fragment 则必须匹配
    if (hash == std::wstring::npos)
        return true;
    return source.substr(hash + 1) == L"g" + std::to_wstring(generation);
}

void register_web_message_event(ICoreWebView2 *webview, EventRegistrationToken *token,
                                const WebHostEventCallbacks &callbacks)
{
    webview->add_WebMessageReceived(
        Microsoft::WRL::Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [callbacks](ICoreWebView2 *,
                        ICoreWebView2WebMessageReceivedEventArgs *args) -> HRESULT {
                if (!*callbacks.alive || !args || !callbacks.message)
                    return S_OK;
                LPWSTR source = nullptr;
                LPWSTR json = nullptr;
                args->get_Source(&source);
                args->get_WebMessageAsJson(&json);
                const bool current = source && callbacks.generation
                    && web_source_matches_generation(source, *callbacks.generation);
                if (current && json)
                    callbacks.message(wide_to_utf8(json));
                if (source)
                    CoTaskMemFree(source);
                if (json)
                    CoTaskMemFree(json);
                return S_OK;
            })
            .Get(),
        token);
}

void register_navigation_event(ICoreWebView2 *webview, EventRegistrationToken *token,
                                const WebHostEventCallbacks &callbacks)
{
    webview->add_NavigationCompleted(
        Microsoft::WRL::Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [callbacks](ICoreWebView2 *,
                        ICoreWebView2NavigationCompletedEventArgs *args) -> HRESULT {
                if (!*callbacks.alive)
                    return S_OK;
                BOOL success = FALSE;
                if (args)
                    args->get_IsSuccess(&success);
                if (!success) {
                    if (callbacks.load_failed)
                        callbacks.load_failed();
                    return S_OK;
                }
                log_line(L"page loaded");
                mote::perfMark("win:nav_finish");
                if (callbacks.page_loaded)
                    callbacks.page_loaded();
                return S_OK;
            })
            .Get(),
        token);
}

void register_accelerator_event(ICoreWebView2Controller *controller,
                                EventRegistrationToken *token,
                                const WebHostEventCallbacks &callbacks)
{
    if (!callbacks.accelerator)
        return;
    // WebView2 在消息循环之前截获键盘，TranslateAccelerator 只对原生菜单生效；
    // 编辑区里的组合键统一在这里交给外壳（Ctrl+V 的图片粘贴也走这条）。
    controller->add_AcceleratorKeyPressed(
        Microsoft::WRL::Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
            [callbacks](ICoreWebView2Controller *,
                        ICoreWebView2AcceleratorKeyPressedEventArgs *args) -> HRESULT {
                if (!*callbacks.alive || !args || !callbacks.accelerator)
                    return S_OK;
                COREWEBVIEW2_KEY_EVENT_KIND kind = COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN;
                args->get_KeyEventKind(&kind);
                if (kind != COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN
                    && kind != COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN)
                    return S_OK;
                UINT key = 0;
                args->get_VirtualKey(&key);
                WORD modifiers = 0;
                if (GetKeyState(VK_CONTROL) < 0)
                    modifiers |= FCONTROL;
                if (GetKeyState(VK_SHIFT) < 0)
                    modifiers |= FSHIFT;
                if (GetKeyState(VK_MENU) < 0)
                    modifiers |= FALT;
                if (callbacks.accelerator(key, modifiers))
                    args->put_Handled(TRUE);
                return S_OK;
            })
            .Get(),
        token);
}

} // namespace
