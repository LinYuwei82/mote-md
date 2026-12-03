// Fenestra 网络层：清单拉取交给 fns::updater 的系统 HttpClient（Windows = WinHTTP），
// mote 不再自己维护 WinHTTP 代码。只在后台线程调用（get 是同步阻塞接口）。

const wchar_t *network_error_text(fns::updater::UpdateError code)
{
    using fns::updater::UpdateError;
    switch (code) {
    case UpdateError::Network:
        return L"网络请求失败";
    case UpdateError::HttpStatus:
        return L"服务器返回非 200 状态";
    case UpdateError::UnsupportedPlatform:
        return L"当前平台没有可用的网络实现";
    default:
        return L"拉取更新清单失败";
    }
}

bool fetch_url(const std::wstring &url, std::string *body, std::wstring *error)
{
    std::unique_ptr<fns::updater::HttpClient> client = fns::updater::make_system_http_client();
    if (!client) {
        if (error)
            *error = L"当前平台没有可用的网络实现";
        return false;
    }
    auto response = client->get(wide_to_utf8(url));
    if (!response) {
        if (error)
            *error = network_error_text(response.error());
        return false;
    }
    if (response->status != 200) {
        if (error)
            *error = L"服务器返回 HTTP " + std::to_wstring(response->status);
        return false;
    }
    *body = std::move(response->body);
    return true;
}
