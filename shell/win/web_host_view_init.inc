void WebHostView::initialize()
{
    // 动态加载 Loader，不引入 WebView2Loader.lib；
    // 缺失时给出可操作的提示，而不是启动即崩。
    loader_ = LoadLibraryW(L"WebView2Loader.dll");
    if (!loader_) {
        log_line(L"load WebView2Loader.dll failed");
        fail(L"缺少 WebView2Loader.dll。\n\n请重新解压完整压缩包，或重新安装 Mote。");
        return;
    }
    log_line(L"WebView2Loader.dll loaded");

    auto get_version = reinterpret_cast<GetVersionFn>(
        GetProcAddress(loader_, "GetAvailableCoreWebView2BrowserVersionString"));
    auto create_environment = reinterpret_cast<CreateEnvironmentFn>(
        GetProcAddress(loader_, "CreateCoreWebView2EnvironmentWithOptions"));
    if (!get_version || !create_environment) {
        log_line(L"GetProcAddress failed");
        fail(L"WebView2Loader.dll 版本不匹配（缺少环境创建接口）。");
        return;
    }

    LPWSTR version = nullptr;
    const HRESULT version_result = get_version(nullptr, &version);
    if (FAILED(version_result) || !version) {
        log_line(L"GetAvailableCoreWebView2BrowserVersionString failed");
        fail(L"未检测到 Microsoft Edge WebView2 Runtime。\n\n"
             L"请安装运行时后重试：https://go.microsoft.com/fwlink/p/?LinkId=2124703");
        return;
    }
    log_line((std::wstring(L"WebView2 runtime: ") + version).c_str());
    CoTaskMemFree(version);
    mote::perfMark("win:runtime_probe");

    const std::wstring data_directory = user_data_directory();
    log_line((std::wstring(L"data dir: ") + data_directory).c_str());
    mote::perfMark("win:env_call");
    const HRESULT created = create_environment(
        nullptr, data_directory.c_str(), nullptr,
        Microsoft::WRL::Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this](HRESULT result, ICoreWebView2Environment *environment) -> HRESULT {
                log_line(L"env callback fired");
                mote::perfMark("win:webview_env");
                if (!*alive_)
                    return S_OK;
                if (FAILED(result) || !environment) {
                    log_line(L"env creation failed");
                    fail(L"WebView2 环境创建失败。");
                    return S_OK;
                }
                environment_ = environment;
                environment_->CreateCoreWebView2Controller(
                    parent_,
                    Microsoft::WRL::Callback<
                        ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [this](HRESULT controller_result,
                               ICoreWebView2Controller *controller) -> HRESULT {
                            log_line(L"controller callback fired");
                            mote::perfMark("win:webview_controller");
                            if (*alive_)
                                on_controller_created(controller_result, controller);
                            return S_OK;
                        })
                        .Get());
                return S_OK;
            })
            .Get());
    if (FAILED(created)) {
        log_line(L"CreateCoreWebView2EnvironmentWithOptions failed");
        fail(L"WebView2 环境创建失败。");
    }
}

#include "web_host_view_events.inc"

void WebHostView::on_controller_created(HRESULT result, ICoreWebView2Controller *controller)
{
    if (FAILED(result) || !controller) {
        fail(L"WebView2 控制器创建失败。");
        return;
    }
    controller_ = controller;
    controller_->put_IsVisible(TRUE);
    prepare_webview_controller(controller_, parent_);

    if (FAILED(controller_->get_CoreWebView2(webview_.GetAddressOf())) || !webview_) {
        fail(L"WebView2 初始化失败。");
        return;
    }

    // 必须在 get_CoreWebView2 之后设置：此前 webview_ 还是空的，条件会直接短路。
    prepare_webview_settings(webview_.Get());
    webview_->AddScriptToExecuteOnDocumentCreated(kBridgeScript, nullptr);

    WebHostEventCallbacks callbacks;
    callbacks.alive = alive_;
    callbacks.generation = &generation_;
    callbacks.message = message_;
    callbacks.page_loaded = page_loaded_;
    callbacks.load_failed = [this] { fail(L"编辑器页面加载失败。"); };
    callbacks.accelerator = accelerator_;
    register_web_message_event(webview_.Get(), &message_token_, callbacks);
    register_navigation_event(webview_.Get(), &navigation_token_, callbacks);
    register_accelerator_event(controller_.Get(), &accelerator_token_, callbacks);

    if (page_pending_) {
        page_pending_ = false;
        load_page(pending_dir_, pending_blank_);
        pending_blank_ = false;
    }
}

