// MoteBuildMainMenu 的分组填充函数。菜单顺序、target/action、快捷键与文案
// 均与原实现一致；主函数负责创建并挂接菜单，这里只填充各组内容。

static void MotePopulateApplicationMenu(NSMenu *appMenu, id commandTarget)
{
    // 「关于 Mote」走自定义面板（图标/版本(构建号)/版权/官网/检查更新），
    // 与 Windows 端 about_dialog 同一套文案
    NSMenuItem *aboutItem = [[NSMenuItem alloc] initWithTitle:@"关于 Mote"
                                                        action:@selector(showAboutWindow:)
                                                 keyEquivalent:@""];
    aboutItem.target = commandTarget;
    [appMenu addItem:aboutItem];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItem:[[NSMenuItem alloc] initWithTitle:@"隐藏 Mote"
                                                action:@selector(hide:)
                                         keyEquivalent:@"h"]];
    NSMenuItem *hideOthers = [[NSMenuItem alloc] initWithTitle:@"隐藏其他"
                                                       action:@selector(hideOtherApplications:)
                                                keyEquivalent:@"h"];
    hideOthers.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    [appMenu addItem:hideOthers];
    [appMenu addItem:[[NSMenuItem alloc] initWithTitle:@"显示全部"
                                                action:@selector(unhideAllApplications:)
                                         keyEquivalent:@""]];
    [appMenu addItem:[NSMenuItem separatorItem]];
    // 「检查更新…」走自研入口（拉 manifest.json 判定），确认安装后才转给 Sparkle
    NSMenuItem *checkUpdate =
        [[NSMenuItem alloc] initWithTitle:@"检查更新…"
                                   action:@selector(checkForUpdatesFromMenu:)
                            keyEquivalent:@""];
    checkUpdate.target = commandTarget;
    [appMenu addItem:checkUpdate];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItem:[[NSMenuItem alloc] initWithTitle:@"退出 Mote"
                                                action:@selector(terminate:)
                                         keyEquivalent:@"q"]];
}

static NSMenuItem *MoteBuildCommandItem(const mote::CommandId commandId,
                                        id commandTarget, SEL commandAction)
{
    const mote::CommandSpec *spec = mote::findCommand(commandId);
    if (!spec)
        return nil;
    // 标准编辑动作交给响应链（见 StandardEditAction 注释），其余命令仍走自定义入口
    const SEL standardEdit = StandardEditAction(commandId);
    NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:TitleOf(*spec)
                                                 action:standardEdit ?: commandAction
                                          keyEquivalent:@""];
    item.target = standardEdit ? nil : commandTarget;
    item.tag = static_cast<NSInteger>(commandId);
    if (!spec->shortcuts.empty()) {
        NSString *key = nil;
        NSEventModifierFlags flags = 0;
        NSString *shortcut = [NSString stringWithUTF8String:spec->shortcuts.front().c_str()];
        if (MoteShortcutToKeyEquivalent(shortcut, &key, &flags)) {
            item.keyEquivalent = key;
            item.keyEquivalentModifierMask = flags;
        }
    }
    if (spec->checkable)
        item.state = NSControlStateValueOff;
    return item;
}

static void MoteAddRecentDocumentsItem(NSMenu *menu, id commandTarget)
{
    // 「打开最近…」：条目在菜单展开时由 delegate（AppDelegate）重建
    [menu addItem:[NSMenuItem separatorItem]];
    NSMenuItem *recentHolder = [[NSMenuItem alloc] initWithTitle:@"打开最近…"
                                                          action:nil
                                                   keyEquivalent:@""];
    NSMenu *recentMenu = [[NSMenu alloc] initWithTitle:@"打开最近…"];
    recentMenu.identifier = MoteRecentMenuIdentifier;
    recentMenu.autoenablesItems = NO;
    recentMenu.delegate = (id<NSMenuDelegate>)commandTarget;
    recentHolder.submenu = recentMenu;
    [menu addItem:recentHolder];
}

static void MotePopulateCommandMenu(NSMenu *menu, const mote::MenuSpec &menuSpec,
                                    id commandTarget, SEL commandAction)
{
    for (const mote::CommandId id : menuSpec.items) {
        if (id == mote::CommandId::Separator) {
            [menu addItem:[NSMenuItem separatorItem]];
            continue;
        }
        NSMenuItem *item = MoteBuildCommandItem(id, commandTarget, commandAction);
        if (item)
            [menu addItem:item];
    }
    if (menuSpec.id == mote::MenuId::File)
        MoteAddRecentDocumentsItem(menu, commandTarget);
}

static void MotePopulateWindowMenu(NSMenu *windowMenu)
{
    [windowMenu addItem:[[NSMenuItem alloc] initWithTitle:@"最小化"
                                                   action:@selector(performMiniaturize:)
                                            keyEquivalent:@"m"]];
    [windowMenu addItem:[[NSMenuItem alloc] initWithTitle:@"关闭"
                                                   action:@selector(performClose:)
                                            keyEquivalent:@"w"]];
}
