namespace {

// build_page 的目录、外部资源与 HTML 组装阶段。所有文件副作用和 perfMark
// 保持原来的执行时机；WebHostView 的成员更新仍由 build_page 负责。

struct EditorPageContext {
    std::string base_dir;
    bool blank_start = false;
    std::wstring web_dir;
    std::string page;
    std::string css;
    std::string js;
    std::wstring directory;
    bool stable_assets = false;
    std::wstring mermaid_path;
    std::string mermaid_stub;
    bool mermaid_available = false;
};

bool load_editor_page_sources(EditorPageContext &context)
{
    context.web_dir = exe_directory() + L"\\web";
    context.page = read_file(context.web_dir + L"\\editor.html");
    context.css = read_file(context.web_dir + L"\\editor.css");
    context.js = read_file(context.web_dir + L"\\editor.js");
    if (context.page.empty() || context.css.empty() || context.js.empty())
        return false;
    mote::perfMark("win:page_read");
    return true;
}

bool directory_under_user_profile(const std::wstring &dir)
{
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
}

void select_editor_page_directory(EditorPageContext &context)
{
    // 页目录选择与 core 的免重载判定同口径：文档目录在 %USERPROFILE% 内
    // （或未命名）→ 页面固定写 %TEMP%\MoteNative，换目录无需重载；
    // 越界目录 → 页面写进该目录（沿用旧的读权限形态），由 core 触发重载。
    const std::wstring base_w = utf8_to_wide(context.base_dir);
    context.stable_assets = context.base_dir.empty() || directory_under_user_profile(base_w);
    if (context.stable_assets) {
        wchar_t temp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, temp);
        context.directory = temp;
        if (!context.directory.empty() && context.directory.back() == L'\\')
            context.directory.pop_back();
        context.directory += L"\\MoteNative";
        std::error_code ec;
        std::filesystem::create_directories(context.directory, ec);
    } else {
        context.directory = base_w;
    }
}

void prepare_mermaid_asset(EditorPageContext &context)
{
    // mermaid.min.js（3.3MB）不再内联进页面，也不再每次启动按 PID 拷贝：
    // 启动/换页常见路径（空白或 %USERPROFILE% 内文档）把库放到 %TEMP% 的
    // 稳定位置，文件名带源文件大小 + mtime，升级后自动换新文件。
    std::error_code ec;
    const std::wstring source = context.web_dir + L"\\mermaid.min.js";
    const auto size = std::filesystem::file_size(source, ec);
    context.mermaid_available = !ec && size > 0;
    if (!context.mermaid_available)
        return;

    if (context.stable_assets) {
        const std::wstring stamp = file_stamp(source);
        if (!stamp.empty()) {
            context.mermaid_path =
                context.directory + L"\\.mote-mermaid-" + stamp + L".js";
            if (ensure_asset_copy(source, context.mermaid_path)) {
                const std::string url =
                    wide_to_utf8(file_url_for_path(context.mermaid_path));
                if (!url.empty())
                    context.mermaid_stub = "window.MOTE_MERMAID_SRC=\"" + url + "\";";
            }
        }
        return;
    }

    context.mermaid_path = context.directory + L"\\.mote-mermaid-"
        + std::to_wstring(GetCurrentProcessId()) + L".js";
    std::error_code copy_ec;
    const auto have = std::filesystem::file_size(context.mermaid_path, copy_ec);
    if (copy_ec || have != size) {
        std::filesystem::copy_file(source, context.mermaid_path,
            std::filesystem::copy_options::overwrite_existing, copy_ec);
    }
    context.mermaid_stub = "window.MOTE_MERMAID_SRC=\".mote-mermaid-"
        + std::to_string(GetCurrentProcessId()) + ".js\";";
}

std::string editor_font_style(const EditorPageContext &context)
{
    // 字体同样走稳定外部文件：不再每次启动读 276 KB 并 base64 成 369 KB。
    // 文件放在页面同目录，用绝对 file:// URL 引用，避免被文档 <base> 改写。
    if (!context.stable_assets)
        return wide_to_utf8(font_face_css());

    const std::wstring source = exe_directory() + L"\\fonts\\JetBrainsMono-Light.ttf";
    const std::wstring stamp = file_stamp(source);
    if (stamp.empty())
        return {};
    const std::wstring font_path = context.directory + L"\\.mote-font-" + stamp + L".ttf";
    ensure_asset_copy(source, font_path);
    const std::string url = wide_to_utf8(file_url_for_path(font_path));
    return url.empty() ? std::string() : font_face_css_url(url);
}

void inline_editor_page(EditorPageContext &context)
{
    std::string style = editor_font_style(context);
    style += context.css;
    replace_all(context.page, "__MOTE_CSS__", style);
    replace_all(context.page, "__MOTE_MERMAID__", context.mermaid_stub);
    const std::string flag = inline_proto_enabled()
        ? "window.MOTE_INLINE_PROTO=true;"
        : "window.MOTE_INLINE_PROTO=false;";
    const std::string perf_flag = mote::perfEnabled() ? "window.MOTE_PERF=true;" : "";
    const std::string blank_flag = context.blank_start ? "window.MOTE_START_BLANK=true;" : "";
    replace_all(context.page, "__MOTE_JS__", flag + perf_flag + blank_flag + context.js);
    mote::perfMark("win:page_inlined");

    if (!context.base_dir.empty()) {
        const std::string base = html_escape(directory_url(context.base_dir));
        const size_t head = context.page.find("</head>");
        if (!base.empty() && head != std::string::npos)
            context.page.insert(head, "<base href=\"" + base + "\">");
    }
}

} // namespace
