void Shell::openDocument()
{
    prepareForReplace(AfterSave::OpenDialog, {});
}

void Shell::openPath(const std::string &path)
{
    if (path.empty())
        return;
    std::string resolved = path;
    try {
        resolved = wide_to_utf8(std::filesystem::absolute(
            std::filesystem::path(utf8_to_wide(path))).wstring());
    } catch (...) {
    }
    std::string text;
    if (!read_text_file(resolved, &text)) {
        MoteAlert(hwnd_, L"无法打开", "读取文件失败：\n" + resolved);
        return;
    }
    doc_.path = resolved;
    doc_.directory = parent_dir(resolved);
    doc_.last_text = text;
    doc_.crlf = text.find("\r\n") != std::string::npos;
    doc_.save_as_requested = false;
    LogLine("NATIVE open path=" + resolved);
    if (controller_)
        controller_->setMarkdown(text, doc_.directory);
    recent_files().add(resolved);
    updateTitle();
    rebuildMenu();
    showStatus("已打开：" + resolved);
}

bool Shell::isShowingPath(const std::string &path) const
{
    return !doc_.path.empty() && same_path(doc_.path, path);
}

void Shell::startBlank()
{
    doc_.path.clear();
    doc_.directory.clear();
    doc_.last_text.clear();
    doc_.crlf = false;
    doc_.save_as_requested = false;
    doc_.blank_load = true;
    if (controller_)
        controller_->startBlank();
    updateTitle();
}

void Shell::startNewDocument()
{
    doc_.path.clear();
    doc_.directory.clear();
    doc_.last_text.clear();
    doc_.crlf = false;
    doc_.save_as_requested = false;
    if (controller_)
        controller_->newDocument();
    updateTitle();
    showStatus("新建文档");
}

void Shell::beginSave(bool save_as)
{
    if (!controller_)
        return;
    if (!save_as && !doc_.path.empty() && !controller_->dirty()) {
        showStatus("没有需要保存的修改");
        return;
    }
    doc_.save_as_requested = save_as;
    controller_->requestSnapshot();
}

void Shell::saveText(const std::string &text)
{
    if (!controller_)
        return;
    std::string path = doc_.path;
    if (path.empty() || doc_.save_as_requested) {
        const std::string dir = doc_.directory.empty() ? documents_dir() : doc_.directory;
        const std::string suggested = path.empty() ? dir + "\\未命名.md" : path;
        const std::string forced = env_string("MOTE_SAVE_AS");
        path = !forced.empty() ? forced
                               : MoteSaveDialog(hwnd_, L"另存为", suggested, L"md");
        if (path.empty()) {
            resetAfterSave();
            return;
        }
        path = with_extension(path, "md");
    } else {
        const std::string retry = env_string("MOTE_SAVE_RETRY");
        if (!retry.empty())
            path = retry;
    }

    doc_.save_as_requested = false;
    if (!writeText(text, path)) {
        resetAfterSave();
        return;
    }
    doc_.path = path;
    doc_.directory = parent_dir(path);
    doc_.last_text = text;
    LogLine("NATIVE saved path=" + path);
    controller_->notifySaved(text);
    controller_->setBaseDir(doc_.directory);
    updateTitle();
    recent_files().add(path);
    rebuildMenu();
    showStatus("已保存：" + path);
    runAfterSave();
}

bool Shell::writeText(const std::string &text, const std::string &path)
{
    std::string text_out = text;
    if (doc_.crlf) {
        std::string crlf_text;
        crlf_text.reserve(text.size() + text.size() / 20);
        for (const char ch : text) {
            if (ch == '\n' && (crlf_text.empty() || crlf_text.back() != '\r'))
                crlf_text.push_back('\r');
            crlf_text.push_back(ch);
        }
        text_out = std::move(crlf_text);
    }
    if (write_text_file(path, text_out))
        return true;
    MoteAlert(hwnd_, L"保存失败", "无法写入文件：\n" + path);
    return false;
}
