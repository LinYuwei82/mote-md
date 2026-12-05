void Shell::exportHtmlReady(const std::string &html)
{
    const std::string base = !doc_.path.empty() ? parent_dir(doc_.path)
        : (!doc_.directory.empty() ? doc_.directory : documents_dir());
    int missing = 0;
    const std::string inlined = MoteInlineLocalImages(html, base, &missing);

    std::string title = doc_.path.empty() ? std::string("未命名") : file_name(doc_.path);
    const size_t dot = title.find_last_of('.');
    if (dot != std::string::npos)
        title = title.substr(0, dot);
    const std::string forced = env_string("MOTE_HTML_AS");
    std::string path = forced;
    if (path.empty())
        path = MoteSaveDialog(hwnd_, L"导出 HTML", base + "\\" + title + ".html", L"html");
    if (path.empty())
        return;
    path = with_extension(path, "html");
    if (!write_text_file(path, inlined)) {
        MoteAlert(hwnd_, L"导出失败", "无法写入文件：\n" + path);
        return;
    }
    showStatus(missing > 0
        ? "已导出 HTML（" + std::to_string(missing) + " 张图片缺失）：" + path
        : "已导出 HTML：" + path);
}

void Shell::exportPdfPrompt()
{
    if (!controller_)
        return;
    if (doc_.path.empty()) {
        after_.action = AfterSave::ExportPdf;
        beginSave(true);
        return;
    }
    const std::string forced = env_string("MOTE_PDF_AS");
    std::string path = forced;
    if (path.empty()) {
        const std::string suggested = with_extension(doc_.path, "pdf");
        path = MoteSaveDialog(hwnd_, L"导出 PDF", suggested, L"pdf");
    }
    if (path.empty())
        return;
    path = with_extension(path, "pdf");
    showStatus("正在导出 PDF…");
    controller_->requestExportPdf(path);
}

void Shell::exportPdfRequested(const std::string &path)
{
    if (!webview_) {
        MoteAlert(hwnd_, L"导出失败", "WebView 尚未就绪。");
        return;
    }
    std::error_code ec;
    std::filesystem::remove(std::filesystem::path(utf8_to_wide(path)), ec);
    LogLine("NATIVE export pdf path=" + path);

    PdfHost host;
    host.evaluate = [this](const std::string &script,
                           std::function<void(bool, const std::string &)> callback) {
        webview_->eval_with_result(
            script, [callback = std::move(callback)](const fns::kernel::EvalResult &result) {
                // MoteExportPdf 的 pdfEnd() 传空回调；不能对空 std::function 发调用，
                // 否则异步结果回来时会 std::bad_function_call 直接终止进程。
                if (callback)
                    callback(result.ok, result.value);
            });
    };
    host.print = [this](const std::string &target, double scale,
                        std::function<void(bool)> callback) {
        // Fenestra 的 Windows 后端不暴露 A4/缩放参数，PrintToPdf 走默认页面设置。
        if (std::abs(scale - 1.0) > 0.001)
            LogLine("NATIVE pdf scale ignored: " + std::to_string(scale));
        if (!webview_->export_pdf(target,
                [callback](const fns::kernel::PdfExportResult &result) {
                    if (callback)
                        callback(result.ok);
                }))
            if (callback)
                callback(false);
    };
    MoteExportPdf(host, path, [this, path](bool ok, const std::string &message) {
        LogLine(std::string("NATIVE pdf ok=") + (ok ? "1" : "0") + " path=" + path
                + " message=" + message);
        if (ok) {
            showStatus("已导出 PDF：" + path);
            return;
        }
        MoteAlert(hwnd_, L"导出失败", message);
        showStatus("PDF 导出失败");
    });
}
