- (void)applyViewState:(const mote::ViewState &)state
{
    _view.toc = state.toc;
    _view.source = state.source;
    [self updateMenuStates];
    if (MoteKeyLogEnabled())
        std::fprintf(stderr, "NATIVE view toc=%d source=%d zoom=%.2f\n", state.toc ? 1 : 0,
                     state.source ? 1 : 0, state.zoom);
    if (std::abs(state.zoom - _view.lastZoom) > 0.001) {
        _view.lastZoom = state.zoom;
        [self showStatus:[NSString stringWithFormat:@"缩放：%d%%", (int)lround(state.zoom * 100)]];
    }
}

- (void)updateMenuStates
{
    // 菜单是应用级共享的：只有 keyWindow 的状态才反映到菜单上
    if (!self.window.isKeyWindow)
        return;
    void (^setState)(mote::CommandId, BOOL) = ^(mote::CommandId id, BOOL on) {
        NSMenuItem *item = gCommandItems[@(static_cast<NSInteger>(id))];
        item.state = on ? NSControlStateValueOn : NSControlStateValueOff;
    };
    setState(mote::CommandId::ToggleToc, _view.toc);
    setState(mote::CommandId::ToggleSource, _view.source);
    setState(mote::CommandId::ToggleDark, _view.dark);
    setState(mote::CommandId::FollowSystem, _view.followSystem);

    NSMenuItem *pdf = gCommandItems[@(static_cast<NSInteger>(mote::CommandId::ExportPdf))];
    pdf.enabled = !_view.source;
}

#pragma mark - 主题

- (BOOL)systemIsDark
{
    NSAppearanceName name = [NSApp.effectiveAppearance
        bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]];
    return [name isEqualToString:NSAppearanceNameDarkAqua];
}

- (void)applyTheme
{
    if (_view.followSystem)
        _view.dark = [self systemIsDark];
    _controller->setTheme(_view.dark ? "dark" : "light");
    [self updateMenuStates];
}

