#pragma mark - 命令

- (void)performCommandWithTag:(NSInteger)tag
{
    [self performCommand:static_cast<mote::CommandId>(tag)];
}

- (void)performCommand:(mote::CommandId)command
{
    const mote::CommandSpec *spec = mote::findCommand(command);
    if (KeyLogEnabled() && spec)
        std::fprintf(stderr, "NATIVE command %s\n", spec->title.c_str());

    if ([self performDocumentCommand:command])
        return;
    if ([self performEditCommand:command])
        return;
    if ([self performViewCommand:command])
        return;

    // 剩余的是格式命令：动作名由 core 命令表给出，前端统一解释。
    if (spec && !spec->formatAction.empty())
        _controller->applyFormat(spec->formatAction);
}

- (BOOL)performDocumentCommand:(mote::CommandId)command
{
    switch (command) {
    case mote::CommandId::New:
        [self newDocument];
        return YES;
    case mote::CommandId::NewWindow:
        [MoteFenestraAppRouter() openNewWindow];
        return YES;
    case mote::CommandId::Open:
        [self openDocument];
        return YES;
    case mote::CommandId::Save:
        [self beginSaveAs:NO];
        return YES;
    case mote::CommandId::SaveAs:
        [self beginSaveAs:YES];
        return YES;
    case mote::CommandId::ExportHtml:
        _controller->requestExportHtml([self displayName].UTF8String);
        return YES;
    case mote::CommandId::ExportPdf:
        if (_view.source) {
            [self showStatus:@"源码模式下不能导出 PDF，先退出源码模式"];
        } else {
            [self exportPdf];
        }
        return YES;
    default:
        return NO;
    }
}

- (BOOL)performEditCommand:(mote::CommandId)command
{
    switch (command) {
    case mote::CommandId::Undo:
        _controller->undo();
        return YES;
    case mote::CommandId::Redo:
        _controller->redo();
        return YES;
    // 普通选区交给 WKWebView 标准编辑通道；跨块选区由页面算内容，
    // 走 core 的 clipboardCommand。
    case mote::CommandId::Cut:
        if (_controller->crossSelection())
            _controller->clipboardCommand("cut");
        else
            [self performStandardEdit:fns::kernel::StandardEditCommand::Cut];
        return YES;
    case mote::CommandId::Copy:
        if (_controller->crossSelection())
            _controller->clipboardCommand("copy");
        else
            [self performStandardEdit:fns::kernel::StandardEditCommand::Copy];
        return YES;
    case mote::CommandId::Paste:
        [self performStandardEdit:fns::kernel::StandardEditCommand::Paste];
        return YES;
    case mote::CommandId::SelectAll:
        [self performStandardEdit:fns::kernel::StandardEditCommand::SelectAll];
        return YES;
    default:
        return NO;
    }
}

- (void)performStandardEdit:(fns::kernel::StandardEditCommand)edit
{
    _runtime->perform_standard_edit(edit, _windowIndex);
}

- (BOOL)performViewCommand:(mote::CommandId)command
{
    switch (command) {
    case mote::CommandId::ToggleToc:
        _controller->toggleToc();
        return YES;
    case mote::CommandId::ToggleSource:
        _controller->toggleSource();
        return YES;
    case mote::CommandId::ToggleDark:
        _view.followSystem = NO;
        _view.dark = !_view.dark;
        [self applyTheme];
        return YES;
    case mote::CommandId::FollowSystem:
        _view.followSystem = YES;
        [self applyTheme];
        return YES;
    case mote::CommandId::ZoomIn:
        _controller->zoomBy(1);
        return YES;
    case mote::CommandId::ZoomOut:
        _controller->zoomBy(-1);
        return YES;
    case mote::CommandId::ZoomReset:
        _controller->resetZoom();
        return YES;
    default:
        return NO;
    }
}

- (NSEvent *)interceptKeyDown:(NSEvent *)event
{
    if (NSApp.modalWindow || !_windowBridge.isKeyWindow)
        return event;

    if (KeyLogEnabled()) {
        std::fprintf(stderr, "NATIVE keydown chars=%s flags=%lu\n",
                     event.charactersIgnoringModifiers.UTF8String,
                     (unsigned long)event.modifierFlags);
    }

    for (const mote::MenuSpec &menu : mote::menus()) {
        for (const mote::CommandId id : menu.items) {
            const mote::CommandSpec *spec = mote::findCommand(id);
            if (!spec)
                continue;
            for (const std::string &shortcut : spec->shortcuts) {
                NSString *text = [NSString stringWithUTF8String:shortcut.c_str()];
                if (MoteFenestraEventMatchesShortcut(event, text)) {
                    if (KeyLogEnabled())
                        std::fprintf(stderr, "NATIVE key matched %s\n", shortcut.c_str());
                    [self performCommand:id];
                    return nil;
                }
            }
        }
    }
    return event;
}
