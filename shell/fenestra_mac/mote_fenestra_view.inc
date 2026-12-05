#pragma mark - 视图状态与菜单

- (void)applyViewState:(const mote::ViewState &)state
{
    _view.toc = state.toc;
    _view.source = state.source;
    [self updateMenuStates];
    if (KeyLogEnabled())
        std::fprintf(stderr, "NATIVE view toc=%d source=%d zoom=%.2f\n", state.toc ? 1 : 0,
                     state.source ? 1 : 0, state.zoom);
    if (std::abs(state.zoom - _view.lastZoom) > 0.001) {
        _view.lastZoom = state.zoom;
        [self showStatus:[NSString stringWithFormat:@"缩放：%d%%", (int)lround(state.zoom * 100)]];
    }
}

- (void)updateMenuStates
{
    if (!_windowBridge.isKeyWindow)
        return;
    NSMutableDictionary<NSNumber *, NSMenuItem *> *items = MoteFenestraMenuIndex();
    void (^setState)(mote::CommandId, BOOL) = ^(mote::CommandId id, BOOL on) {
        NSMenuItem *item = items[@(static_cast<NSInteger>(id))];
        item.state = on ? NSControlStateValueOn : NSControlStateValueOff;
    };
    setState(mote::CommandId::ToggleToc, _view.toc);
    setState(mote::CommandId::ToggleSource, _view.source);
    setState(mote::CommandId::ToggleDark, _view.dark);
    setState(mote::CommandId::FollowSystem, _view.followSystem);

    NSMenuItem *pdf = items[@(static_cast<NSInteger>(mote::CommandId::ExportPdf))];
    pdf.enabled = !_view.source;
}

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
