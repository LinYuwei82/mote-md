void Shell::performCommand(mote::CommandId command)
{
    if (!controller_)
        return;
    switch (command) {
    case mote::CommandId::New:
        prepareForReplace(AfterSave::NewDocument, {});
        break;
    case mote::CommandId::NewWindow:
        if (Shell *shell = app_.createWindow({}))
            shell->show();
        break;
    case mote::CommandId::Open:
        openDocument();
        break;
    case mote::CommandId::Save:
        beginSave(false);
        break;
    case mote::CommandId::SaveAs:
        beginSave(true);
        break;
    case mote::CommandId::ExportHtml:
        controller_->requestExportHtml(
            doc_.path.empty() ? std::string("未命名") : file_name(doc_.path));
        break;
    case mote::CommandId::ExportPdf:
        if (view_.source) {
            showStatus("源码模式下不能导出 PDF，先退出源码模式");
            break;
        }
        exportPdfPrompt();
        break;
    case mote::CommandId::Undo:
        controller_->undo();
        break;
    case mote::CommandId::Redo:
        controller_->redo();
        break;
    case mote::CommandId::Cut:
        controller_->clipboardCommand("cut");
        break;
    case mote::CommandId::Copy:
        controller_->clipboardCommand("copy");
        break;
    case mote::CommandId::Paste:
        controller_->clipboardCommand("paste");
        break;
    case mote::CommandId::SelectAll:
        evaluate("document.execCommand('selectAll');");
        break;
    case mote::CommandId::ToggleToc:
        controller_->toggleToc();
        break;
    case mote::CommandId::ToggleSource:
        controller_->toggleSource();
        break;
    case mote::CommandId::ToggleDark:
        view_.follow_system = false;
        view_.dark = !view_.dark;
        applyTheme();
        break;
    case mote::CommandId::FollowSystem:
        view_.follow_system = true;
        view_.dark = systemIsDark();
        applyTheme();
        break;
    case mote::CommandId::ZoomIn:
        controller_->zoomBy(1);
        break;
    case mote::CommandId::ZoomOut:
        controller_->zoomBy(-1);
        break;
    case mote::CommandId::ZoomReset:
        controller_->resetZoom();
        break;
    case mote::CommandId::Separator:
        break;
    default: {
        const mote::CommandSpec *spec = mote::findCommand(command);
        if (spec && !spec->formatAction.empty())
            controller_->applyFormat(spec->formatAction);
        break;
    }
    }
}

void Shell::handleTimer(UINT_PTR id)
{
    switch (id) {
    case kStartupCommandTimer:
        KillTimer(hwnd_, kStartupCommandTimer);
        runStartupCommand();
        break;
    case kOpen2Timer:
        KillTimer(hwnd_, kOpen2Timer);
        runOpen2();
        break;
    case kEvalTimer:
        KillTimer(hwnd_, kEvalTimer);
        runEvalProbe();
        break;
    case kDropProbeTimer:
        KillTimer(hwnd_, kDropProbeTimer);
        runDropProbe(drop_probe_paths_);
        drop_probe_paths_.clear();
        break;
    default:
        break;
    }
}

void Shell::handleSettingChange(WPARAM wparam, LPARAM lparam)
{
    (void)wparam;
    if (!view_.follow_system)
        return;
    if (lparam && wcscmp(reinterpret_cast<const wchar_t *>(lparam), L"ImmersiveColorSet") == 0) {
        view_.dark = systemIsDark();
        applyTheme();
    }
}
