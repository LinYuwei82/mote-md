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

bool WebHostView::build_page(const std::string &base_dir, bool blank_start, std::wstring *url)
{
    const std::wstring web_dir = exe_directory() + L"\\web";
    std::string page = read_file(web_dir + L"\\editor.html");
    const std::string css = read_file(web_dir + L"\\editor.css");
    const std::string js = read_file(web_dir + L"\\editor.js");
    if (page.empty() || css.empty() || js.empty())
        return false;
    mote::perfMark("win:page_read");

    // 页目录选择与 core 的免重载判定同口径：文档目录在 %USERPROFILE% 内
    // （或未命名）→ 页面固定写 %TEMP%\MoteNative，换目录无需重载；
    // 越界目录 → 页面写进该目录（沿用旧的读权限形态），由 core 触发重载。
    std::wstring directory;
    const auto under_profile = [](const std::wstring &dir) {
        wchar_t buf[MAX_PATH] = {};
        const DWORD n = GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH);
        if (n == 0 || n >= MAX_PATH)
            return false;
        std::wstring root = buf;
        while (!root.empty() && root.back() == L'\\')
            root.pop_back();
        if (dir.size() < root.size() || dir.compare(0, root.size(), root) != 0)
            return false;
        return dir.size() == root.size() || dir[root.size()] == L'\\';
    };
    const std::wstring base_w = utf8_to_wide(base_dir);
    const bool stable_assets = base_dir.empty() || under_profile(base_w);
    if (stable_assets) {
        wchar_t temp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, temp);
        directory = temp;
        if (!directory.empty() && directory.back() == L'\\')
            directory.pop_back();
        directory += L"\\MoteNative";
        std::error_code ec;
        std::filesystem::create_directories(directory, ec);
    } else {
        directory = base_w;
    }

    // mermaid.min.js（3.3MB）不再内联进页面，也不再每次启动按 PID 拷贝：
    // 启动/换页常见路径（空白或 %USERPROFILE% 内文档）把库放到 %TEMP% 的
    // 稳定位置，文件名带源文件大小 + mtime，升级后自动换新文件。
    std::error_code mec;
    const std::wstring mermaid_src = web_dir + L"\\mermaid.min.js";
    const auto mermaid_size = std::filesystem::file_size(mermaid_src, mec);
    std::string mermaid_stub;
    std::wstring mermaid_path;
    if (!mec && mermaid_size > 0) {
        if (stable_assets) {
            const std::wstring stamp = file_stamp(mermaid_src);
            if (!stamp.empty()) {
                mermaid_path = directory + L"\\.mote-mermaid-" + stamp + L".js";
                if (ensure_asset_copy(mermaid_src, mermaid_path)) {
                    const std::string source = wide_to_utf8(file_url_for_path(mermaid_path));
                    if (!source.empty())
                        mermaid_stub = "window.MOTE_MERMAID_SRC=\"" + source + "\";";
                }
            }
        } else {
            mermaid_path = directory + L"\\.mote-mermaid-"
                + std::to_wstring(GetCurrentProcessId()) + L".js";
            std::error_code pec;
            const auto have = std::filesystem::file_size(mermaid_path, pec);
            if (pec || have != mermaid_size)
                std::filesystem::copy_file(mermaid_src, mermaid_path,
                    std::filesystem::copy_options::overwrite_existing, pec);
            mermaid_stub = "window.MOTE_MERMAID_SRC=\".mote-mermaid-"
                + std::to_string(GetCurrentProcessId()) + ".js\";";
        }
    }
    if (stable_assets) {
        // 稳定文件跨启动复用，退出时不删
        mermaid_file_.clear();
    } else {
        if (!mermaid_file_.empty() && mermaid_file_ != mermaid_path)
            DeleteFileW(mermaid_file_.c_str());
        mermaid_file_ = (!mec && mermaid_size > 0) ? mermaid_path : std::wstring();
    }
    mote::perfMark("win:mermaid_ready");

    // 字体同样走稳定外部文件：不再每次启动读 276 KB 并 base64 成 369 KB。
    // 文件放在页面同目录，用绝对 file:// URL 引用，避免被文档 <base> 改写。
    std::string style;
    if (stable_assets) {
        const std::wstring font_src = exe_directory() + L"\\fonts\\JetBrainsMono-Light.ttf";
        const std::wstring stamp = file_stamp(font_src);
        if (!stamp.empty()) {
            const std::wstring font_path = directory + L"\\.mote-font-" + stamp + L".ttf";
            ensure_asset_copy(font_src, font_path);
            const std::string source = wide_to_utf8(file_url_for_path(font_path));
            if (!source.empty())
                style = font_face_css_url(source);
        }
    } else {
        style = wide_to_utf8(font_face_css());
    }
    style += css;
    replace_all(page, "__MOTE_CSS__", style);
    replace_all(page, "__MOTE_MERMAID__", mermaid_stub);
    const std::string flag = inline_proto_enabled()
        ? "window.MOTE_INLINE_PROTO=true;"
        : "window.MOTE_INLINE_PROTO=false;";
    const std::string perf_flag = mote::perfEnabled() ? "window.MOTE_PERF=true;" : "";
    const std::string blank_flag = blank_start ? "window.MOTE_START_BLANK=true;" : "";
    replace_all(page, "__MOTE_JS__", flag + perf_flag + blank_flag + js);
    mote::perfMark("win:page_inlined");

    if (!base_dir.empty()) {
        const std::string base = html_escape(directory_url(base_dir));
        const size_t head = page.find("</head>");
        if (!base.empty() && head != std::string::npos) {
            page.insert(head, "<base href=\"" + base + "\">");
        }
    }

    const std::wstring page_path = directory + L"\\.mote-preview-"
        + std::to_wstring(GetCurrentProcessId()) + L".html";
    if (!write_file(page_path, page))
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

