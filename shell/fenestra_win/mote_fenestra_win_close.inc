void Shell::prepareForReplace(AfterSave after, const std::string &path,
                              const std::string &text)
{
    after_.set(after, path, text);
    if (!controller_ || !controller_->dirty()) {
        runAfterSave();
        return;
    }
    switch (MoteConfirmUnsaved(hwnd_, utf8_to_wide(displayName()))) {
    case MoteSaveChoice::Cancel:
        resetAfterSave();
        break;
    case MoteSaveChoice::Discard:
        runAfterSave();
        break;
    case MoteSaveChoice::Save:
        controller_->requestSnapshot();
        break;
    }
}

void Shell::runAfterSave()
{
    const AfterSave after = after_.action;
    const std::string path = after_.path;
    const std::string text = after_.text;
    resetAfterSave();
    switch (after) {
    case AfterSave::None:
        break;
    case AfterSave::OpenDialog: {
        const std::string initial = doc_.directory.empty() ? documents_dir() : doc_.directory;
        const std::string chosen = MoteOpenMarkdownDialog(hwnd_, initial);
        if (!chosen.empty())
            openPath(chosen);
        break;
    }
    case AfterSave::OpenPath:
        openPath(path);
        break;
    case AfterSave::NewDocument:
        startNewDocument();
        break;
    case AfterSave::CloseWindow:
        finishClose();
        break;
    case AfterSave::Quit:
        app_.requestQuit(this);
        break;
    case AfterSave::ExportPdf:
        exportPdfPrompt();
        break;
    case AfterSave::DropText:
        doc_.path.clear();
        doc_.directory.clear();
        doc_.last_text = text;
        doc_.crlf = false;
        if (controller_)
            controller_->setMarkdown(text, std::string());
        updateTitle();
        showStatus("已打开拖入的文本");
        break;
    }
}

void Shell::resetAfterSave()
{
    after_.reset();
}

void Shell::dropReceived(const std::string &name, const std::string &text)
{
    (void)name;
    prepareForReplace(AfterSave::DropText, {}, text);
}

void Shell::fileDropRequested(const std::string &path)
{
    if (!path.empty())
        app_.openRequestedPath(path);
}

void Shell::onNativeDrop(const std::vector<std::string> &paths)
{
    const bool debug = !env_string("MOTE_KEYLOG").empty();
    if (debug)
        LogLine("NATIVE drop count=" + std::to_string(paths.size())
                + (paths.empty() ? std::string() : " first=" + paths.front()));
    if (!controller_)
        return;
    const bool accepted = controller_->acceptsNativeFileDrop(paths);
    if (debug)
        LogLine(std::string("NATIVE drop accepted=") + (accepted ? "1" : "0"));
    if (!accepted) {
        if (debug)
            LogLine("NATIVE drop rejected");
        return;
    }
    const bool handled = controller_->handleNativeFileDrop(paths);
    if (debug)
        LogLine(std::string("NATIVE drop handled=") + (handled ? "1" : "0"));
}

bool Shell::requestClose()
{
    if (dirty()) {
        switch (MoteConfirmUnsaved(hwnd_, utf8_to_wide(displayName()))) {
        case MoteSaveChoice::Cancel:
            return false;
        case MoteSaveChoice::Save:
            after_.action = AfterSave::CloseWindow;
            controller_->requestSnapshot();
            return false;
        case MoteSaveChoice::Discard:
            break;
        }
    }
    if (app_.visibleShellCount() <= 1) {
        app_.requestQuit(this);
        return true;
    }
    hideWindow();
    return true;
}

bool Shell::confirmQuit()
{
    if (!dirty())
        return true;
    switch (MoteConfirmUnsaved(hwnd_, utf8_to_wide(displayName()))) {
    case MoteSaveChoice::Cancel:
        return false;
    case MoteSaveChoice::Discard:
        return true;
    case MoteSaveChoice::Save:
        after_.action = AfterSave::Quit;
        controller_->requestSnapshot();
        return false;
    }
    return false;
}

void Shell::finishClose()
{
    if (app_.visibleShellCount() <= 1)
        app_.requestQuit(this);
    else
        hideWindow();
}
