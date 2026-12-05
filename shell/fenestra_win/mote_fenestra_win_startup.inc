void Shell::runStartupCommand()
{
    const std::string name = env_string("MOTE_COMMAND");
    if (name.empty())
        return;
    struct Entry {
        const char *name;
        mote::CommandId command;
    };
    static const Entry table[] = {
        {"new", mote::CommandId::New},
        {"newwindow", mote::CommandId::NewWindow},
        {"open", mote::CommandId::Open},
        {"save", mote::CommandId::Save},
        {"saveas", mote::CommandId::SaveAs},
        {"export", mote::CommandId::ExportHtml},
        {"exportpdf", mote::CommandId::ExportPdf},
        {"undo", mote::CommandId::Undo},
        {"redo", mote::CommandId::Redo},
        {"cut", mote::CommandId::Cut},
        {"copy", mote::CommandId::Copy},
        {"paste", mote::CommandId::Paste},
        {"selectall", mote::CommandId::SelectAll},
        {"bold", mote::CommandId::FormatBold},
        {"italic", mote::CommandId::FormatItalic},
        {"inlinecode", mote::CommandId::FormatInlineCode},
        {"link", mote::CommandId::FormatLink},
        {"h1", mote::CommandId::FormatH1},
        {"h2", mote::CommandId::FormatH2},
        {"h3", mote::CommandId::FormatH3},
        {"paragraph", mote::CommandId::FormatParagraph},
        {"ul", mote::CommandId::FormatUl},
        {"ol", mote::CommandId::FormatOl},
        {"quote", mote::CommandId::FormatQuote},
        {"codeblock", mote::CommandId::FormatCodeBlock},
        {"table", mote::CommandId::FormatTable},
        {"hr", mote::CommandId::FormatHr},
        {"toc", mote::CommandId::ToggleToc},
        {"source", mote::CommandId::ToggleSource},
        {"dark", mote::CommandId::ToggleDark},
        {"follow", mote::CommandId::FollowSystem},
        {"zoomin", mote::CommandId::ZoomIn},
        {"zoomout", mote::CommandId::ZoomOut},
        {"zoomreset", mote::CommandId::ZoomReset},
    };
    for (const Entry &entry : table) {
        if (name == entry.name) {
            LogLine("NATIVE startup command=" + name);
            performCommand(entry.command);
            return;
        }
    }
    LogLine("NATIVE unknown startup command=" + name);
}

void Shell::runOpen2()
{
    const std::string path = env_string("MOTE_OPEN2");
    if (path.empty())
        return;
    mote::perfReset();
    openPath(path);
    mote::perfMark("fenestra_win:open2");
}

void Shell::runEvalProbe()
{
    const std::string script = env_string("MOTE_EVAL");
    if (script.empty() || !webview_)
        return;
    webview_->eval_with_result(script, [](const fns::kernel::EvalResult &result) {
        LogLine(std::string("NATIVE eval ok=") + (result.ok ? "1" : "0")
                + " value=" + result.value + " error=" + result.error);
    });
}

void Shell::runDropProbe(const std::vector<std::string> &paths)
{
    if (!controller_ || paths.empty())
        return;
    const bool accepted = controller_->acceptsNativeFileDrop(paths);
    const bool handled = accepted && controller_->handleNativeFileDrop(paths);
    LogLine(std::string("NATIVE drop accepted=") + (accepted ? "1" : "0")
            + " handled=" + (handled ? "1" : "0"));
}
