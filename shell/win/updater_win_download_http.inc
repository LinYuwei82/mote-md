// download_file 的阶段状态。句柄仍由 InternetHandle 按原顺序管理：
// request → connection → session 逆序析构，文件句柄在下载循环后显式关闭。
struct DownloadRequestContext {
    DownloadRequestContext(DownloadState *state, bool *retryable)
        : state(state), retryable(retryable) {}

    DownloadState *state;
    bool *retryable;
    std::wstring host;
    std::wstring path;
    INTERNET_PORT port = 0;
    DWORD scheme = 0;
    std::unique_ptr<InternetHandle> session;
    std::unique_ptr<InternetHandle> connection;
    std::unique_ptr<InternetHandle> request;

    HINTERNET request_handle() const { return request->get(); }

    bool fail(const std::wstring &message, bool can_retry)
    {
        state->error = message;
        if (retryable)
            *retryable = can_retry;
        return false;
    }
};

bool crack_download_url(const std::wstring &url, DownloadRequestContext &download)
{
    URL_COMPONENTS parts = {};
    parts.dwStructSize = sizeof(parts);
    parts.dwHostNameLength = static_cast<DWORD>(-1);
    parts.dwUrlPathLength = static_cast<DWORD>(-1);
    parts.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts))
        return download.fail(L"更新地址不合法", false);

    download.host.assign(parts.lpszHostName, parts.dwHostNameLength);
    download.path.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
    if (parts.dwExtraInfoLength > 0)
        download.path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    download.port = parts.nPort;
    download.scheme = parts.nScheme;
    return true;
}

bool open_download_session(DownloadRequestContext &download)
{
    download.session = std::make_unique<InternetHandle>(
        WinHttpOpen(L"Mote/" MOTE_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!download.session->get())
        return download.fail(L"无法初始化网络会话", true);
    // 下载可能较慢：连接/发送用短超时，接收放宽到 60 秒
    WinHttpSetTimeouts(download.session->get(), kRequestTimeoutMs, kRequestTimeoutMs,
                       60 * 1000, kRequestTimeoutMs);
    return true;
}

bool open_download_connection(DownloadRequestContext &download)
{
    download.connection = std::make_unique<InternetHandle>(
        WinHttpConnect(download.session->get(), download.host.c_str(), download.port, 0));
    if (!download.connection->get())
        return download.fail(L"无法连接更新服务器", true);

    const DWORD flags = download.scheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    download.request = std::make_unique<InternetHandle>(WinHttpOpenRequest(
        download.connection->get(), L"GET", download.path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!download.request->get())
        return download.fail(L"无法创建下载请求", true);
    return true;
}

bool send_download_request(DownloadRequestContext &download)
{
    if (!WinHttpSendRequest(download.request_handle(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
        || !WinHttpReceiveResponse(download.request_handle(), nullptr))
        return download.fail(L"下载请求失败", true);
    return true;
}

bool check_download_status(DownloadRequestContext &download)
{
    DWORD status = 0;
    DWORD status_size = sizeof(status);
    if (!WinHttpQueryHeaders(download.request_handle(),
                             WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
                             WINHTTP_NO_HEADER_INDEX))
        return download.fail(L"无法读取服务器响应", true);
    if (status != 200) {
        // 5xx 服务器临时错误可重试；4xx（404/403/401 等）直接放弃
        const bool retry = status >= 500 && status < 600;
        return download.fail(L"服务器返回 HTTP " + std::to_wstring(status), retry);
    }
    return true;
}

void read_download_content_length(DownloadRequestContext &download)
{
    // 读 Content-Length：有了才启用百分比进度条
    ULONGLONG content_len = 0;
    DWORD size = sizeof(content_len);
    if (WinHttpQueryHeaders(download.request_handle(),
                            WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER64,
                            WINHTTP_HEADER_NAME_BY_INDEX, &content_len, &size,
                            WINHTTP_NO_HEADER_INDEX)) {
        download.state->expected_size.store(static_cast<long long>(content_len));
    }
}

bool write_download_response(DownloadRequestContext &download, HANDLE file)
{
    std::vector<char> buffer(64 * 1024);
    for (;;) {
        if (download.state->cancel.load())
            return false;
        DWORD read = 0;
        if (!WinHttpReadData(download.request_handle(), buffer.data(),
                             static_cast<DWORD>(buffer.size()), &read)) {
            download.state->error = L"下载中断";
            if (download.retryable)
                *download.retryable = true;
            return false;
        }
        if (read == 0)
            return true;
        DWORD written = 0;
        if (!WriteFile(file, buffer.data(), read, &written, nullptr) || written != read) {
            download.state->error = L"写入更新包失败";
            return false;
        }
        download.state->written += written;
    }
}
