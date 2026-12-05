void WebHostView::load_page(const std::string &base_dir, bool blank_start)
{
    if (!webview_) {
        // 控制器还没建好：记住目录，建好后补一次导航
        page_pending_ = true;
        pending_dir_ = base_dir;
        pending_blank_ = blank_start;
        return;
    }

    ++generation_;
    std::wstring url;
    if (!build_page(base_dir, blank_start, &url)) {
        fail(L"无法准备编辑器页面。\n\n请确认发布包内的 web 目录完整。");
        return;
    }
    log_line(L"navigate editor page");
    webview_->Navigate(url.c_str());
    mote::perfMark("win:navigate");
}

#include "web_host_view_page_assets.inc"

bool WebHostView::build_page(const std::string &base_dir, bool blank_start, std::wstring *url)
{
    EditorPageContext page;
    page.base_dir = base_dir;
    page.blank_start = blank_start;
    if (!load_editor_page_sources(page))
        return false;
    select_editor_page_directory(page);
    prepare_mermaid_asset(page);

    if (page.stable_assets) {
        // 稳定文件跨启动复用，退出时不删
        mermaid_file_.clear();
    } else {
        if (!mermaid_file_.empty() && mermaid_file_ != page.mermaid_path)
            DeleteFileW(mermaid_file_.c_str());
        mermaid_file_ = page.mermaid_available ? page.mermaid_path : std::wstring();
    }
    mote::perfMark("win:mermaid_ready");

    inline_editor_page(page);
    const std::wstring page_path = page.directory + L"\\.mote-preview-"
        + std::to_wstring(GetCurrentProcessId()) + L".html";
    if (!write_file(page_path, page.page))
        return false;
    mote::perfMark("win:page_written");

    if (!page_file_.empty() && page_file_ != page_path)
        DeleteFileW(page_file_.c_str());
    page_file_ = page_path;

    const std::wstring target_url = file_url_for_path(page_path);
    if (target_url.empty())
        return false;
    *url = target_url + L"#g" + std::to_wstring(generation_);
    return true;
}

