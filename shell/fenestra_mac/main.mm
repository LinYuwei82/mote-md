#import <Cocoa/Cocoa.h>

#import "mote_fenestra_menus.h"
#import "mote_fenestra_shell.h"
#import "updater.h"

#include "core/json.h"
#include "core/perf.h"

#include "fns/kernel/platform.h"
#include "fns/kernel/runtime.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace {

// 与旧壳一致：Finder/open 投递的 /private/tmp 与命令行手写的 /tmp 是同一文件。
NSString *CanonicalPath(NSString *path)
{
    if (path.length == 0)
        return path;
    char resolved[PATH_MAX];
    if (realpath(path.UTF8String, resolved)) {
        NSString *value = [NSString stringWithUTF8String:resolved];
        if (value)
            return value;
    }
    return path;
}

std::unique_ptr<fns::kernel::Runtime> gRuntime;

// 关于页只读快照：直接映射 Mote 更新引擎的最近一次结论，不触发检查。
fns::kernel::AboutUpdateStatus CurrentAboutUpdateStatus()
{
    fns::kernel::AboutUpdateStatus status;
    status.current_version = MOTE_VERSION;
#if defined(MOTE_FENESTRA_UPDATER)
    const mote::UpdateCheckSnapshot snapshot =
        [[MoteUpdater sharedUpdater] fenestraUpdateSnapshot];
    status.last_checked_at = snapshot.checked_at;
    status.available_version = snapshot.available_version;
    status.last_error = snapshot.error;
    status.has_update = snapshot.outcome == mote::UpdateCheckOutcome::UpdateAvailable;
    switch (snapshot.outcome) {
    case mote::UpdateCheckOutcome::NotChecked:
        status.last_result = fns::kernel::UpdateCheckResult::NotChecked;
        break;
    case mote::UpdateCheckOutcome::UpToDate:
        status.last_result = fns::kernel::UpdateCheckResult::UpToDate;
        break;
    case mote::UpdateCheckOutcome::UpdateAvailable:
        status.last_result = fns::kernel::UpdateCheckResult::UpdateAvailable;
        break;
    case mote::UpdateCheckOutcome::Failed:
        status.last_result = fns::kernel::UpdateCheckResult::Failed;
        break;
    }
#endif
    return status;
}

} // namespace

// Fenestra 拥有 NSApp.delegate（退出拦截与文件打开都挂在那里），本对象只做
// 应用级路由/菜单/快捷键，不再实现 NSApplicationDelegate。
@interface MoteFenestraAppDelegate : NSObject <MoteFenestraAppRouting>
@property(nonatomic, strong) NSMutableArray<MoteFenestraShell *> *shells;
@property(nonatomic, strong) id keyMonitor;
- (void)bootWithStartupPaths:(NSArray<NSString *> *)paths;
- (void)performCommandTag:(NSInteger)tag;
- (MoteFenestraShell *)keyShell;
- (void)installUpdateMenuItem;
- (void)showAboutWindow:(id)sender;
- (MoteFenestraShell *)createShellWithPending:(NSString *)path index:(std::size_t)index;
- (MoteFenestraShell *)openNewWindowWithPath:(NSString *)path;
@end

@implementation MoteFenestraAppDelegate

- (instancetype)init
{
    self = [super init];
    if (self) {
        _shells = [NSMutableArray array];
        [NSNotificationCenter.defaultCenter
            addObserver:self
               selector:@selector(shellWindowWillClose:)
                   name:MoteFenestraWindowWillCloseNotification
                 object:nil];
        // 不再占用 NSApp.delegate：启动完成/退出清理改由通知观测。
        [NSNotificationCenter.defaultCenter
            addObserver:self
               selector:@selector(appDidFinishLaunching:)
                   name:NSApplicationDidFinishLaunchingNotification
                 object:nil];
        [NSNotificationCenter.defaultCenter
            addObserver:self
               selector:@selector(appWillTerminate:)
                   name:NSApplicationWillTerminateNotification
                 object:nil];
    }
    return self;
}

- (void)bootWithStartupPaths:(NSArray<NSString *> *)paths
{
    // 菜单：唯一来源 core/command_table，经 Fenestra 的 Menu 模型落到 NSMenu。
    // NSApp.mainMenu 在首个窗口创建时才安装，因此应用菜单项要等窗口就绪后再插入。
    gRuntime->set_menu_bar(MoteFenestraBuildMenu());

    __unsafe_unretained MoteFenestraAppDelegate *unsafeSelf = self;
    gRuntime->events().subscribe("menu.command", [unsafeSelf](std::string_view payload) {
        MoteFenestraAppDelegate *delegate = unsafeSelf;
        const int tag = std::atoi(std::string(payload).c_str());
        if (tag > 0)
            [delegate performCommandTag:tag];
    });
    // 运行期文件打开由框架 delegate 承接并发布 file.opened（payload 为路径数组）；
    // 启动期路径仍在下面经 take_pending_documents() 补齐。
    gRuntime->events().subscribe("file.opened", [unsafeSelf](std::string_view payload) {
        MoteFenestraAppDelegate *delegate = unsafeSelf;
        if (!delegate)
            return;
        mote::JsonValue parsed;
        if (!mote::parseJson(payload, parsed) || !parsed.isArray())
            return;
        for (const mote::JsonValue &value : parsed.asArray()) {
            if (!value.isString())
                continue;
            NSString *path = [NSString stringWithUTF8String:value.asString().c_str()];
            if (path.length > 0)
                [delegate openRequestedPath:path];
        }
    });

    [self installKeyMonitor];

    // 启动文档：命令行参数 + macOS 早期 kAEOpenDocuments 缓冲。
    NSMutableArray<NSString *> *startup = [NSMutableArray array];
    for (NSString *path in paths) {
        if (path.length > 0 && ![path hasPrefix:@"-"])
            [startup addObject:CanonicalPath(path)];
    }
    for (const std::string &path : gRuntime->take_pending_documents()) {
        NSString *value = [NSString stringWithUTF8String:path.c_str()];
        if (value.length > 0 && ![startup containsObject:value])
            [startup addObject:value];
    }

    if (startup.count == 0) {
        [self createShellWithPending:nil index:0];
    } else {
        for (NSUInteger i = 0; i < startup.count; ++i) {
            if (i == 0)
                [self createShellWithPending:startup[i] index:0];
            else
                [self openNewWindowWithPath:startup[i]];
        }
    }
    // 首个窗口创建后主菜单才存在：此时再补应用菜单项并打印，避免被后续重建覆盖。
    MoteFenestraApplyAccelerators(NSApp.mainMenu, MoteFenestraMenuIndex());
    [self installUpdateMenuItem];
    if (std::getenv("MOTE_KEYLOG"))
        MoteFenestraDumpMenu(NSApp.mainMenu);
}

- (MoteFenestraShell *)createShellWithPending:(NSString *)path index:(std::size_t)index
{
    MoteFenestraShell *shell = [[MoteFenestraShell alloc]
        initWithRuntime:gRuntime.get()
           windowIndex:index
           pendingFile:path];
    if (!shell)
        return nil;
    [self.shells addObject:shell];
    [shell show];
    // 每个新窗口都会经 Fenestra 重建主菜单，这里补回应用菜单项。
    [self installUpdateMenuItem];
    return shell;
}

- (void)installKeyMonitor
{
    __weak MoteFenestraAppDelegate *weakSelf = self;
    self.keyMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
                                                            handler:^NSEvent *(NSEvent *event) {
        MoteFenestraAppDelegate *delegate = weakSelf;
        MoteFenestraShell *shell = delegate ? [delegate keyShell] : nil;
        return shell ? [shell interceptKeyDown:event] : event;
    }];
}

- (MoteFenestraShell *)keyShell
{
    NSWindow *keyWindow = NSApp.keyWindow;
    for (MoteFenestraShell *shell in self.shells) {
        if (shell.nativeWindow == keyWindow)
            return shell;
    }
    return nil;
}

- (void)performCommandTag:(NSInteger)tag
{
    MoteFenestraShell *shell = [self keyShell];
    if (!shell)
        shell = self.shells.lastObject;
    [shell performCommandWithTag:tag];
}

// 「关于」与「检查更新…」只在平台层（mac 放应用菜单）。Fenestra 的主菜单首项
// 是应用菜单，目前只有「退出」，这里把两项插到它前面并补分隔线。
- (void)installUpdateMenuItem
{
    NSMenuItem *appItem = NSApp.mainMenu.itemArray.firstObject;
    NSMenu *appMenu = appItem.submenu;
    if (!appMenu)
        return;
    for (NSMenuItem *existing in appMenu.itemArray) {
        if ([existing.title isEqualToString:@"关于 Mote"])
            return;
    }
    NSMenuItem *about = [[NSMenuItem alloc] initWithTitle:@"关于 Mote"
                                                   action:@selector(showAboutWindow:)
                                            keyEquivalent:@""];
    about.target = self;
    NSMenuItem *check = [[NSMenuItem alloc] initWithTitle:@"检查更新…"
                                                   action:@selector(checkForUpdatesFromMenu:)
                                            keyEquivalent:@""];
    check.target = [MoteUpdater sharedUpdater];
    [appMenu insertItem:about atIndex:0];
    [appMenu insertItem:[NSMenuItem separatorItem] atIndex:1];
    [appMenu insertItem:check atIndex:2];
    [appMenu insertItem:[NSMenuItem separatorItem] atIndex:3];
}

// 打开 Fenestra 默认关于页：版本/构建/更新状态/诊断路径 + 应用扩展字段/链接/动作。
- (void)showAboutWindow:(id)sender
{
    (void)sender;
    if (gRuntime)
        gRuntime->show_about_window();
    // 关于页窗口同样会重建主菜单，补回「关于 / 检查更新」。
    [self installUpdateMenuItem];
}

#pragma mark - 路由

- (void)openNewWindow
{
    [self openNewWindowWithPath:nil];
}

- (MoteFenestraShell *)openNewWindowWithPath:(NSString *)path
{
    fns::kernel::WindowOptions options;
    options.title = "Mote";
    options.width = 1180;
    options.height = 820;
    if (!gRuntime->create_window(options)) {
        return nil;
    }
    const std::size_t index = gRuntime->window_count() - 1;
    MoteFenestraShell *shell = [self createShellWithPending:path index:index];
    if (shell)
        gRuntime->window_at(index)->show();
    return shell;
}

- (void)openRequestedPath:(NSString *)path
{
    path = CanonicalPath(path);
    if (path.length == 0)
        return;
    for (MoteFenestraShell *shell in self.shells) {
        if ([shell isShowingPath:path]) {
            [shell show];
            return;
        }
    }
    [self openNewWindowWithPath:path];
}

- (void)shellWindowWillClose:(NSNotification *)notification
{
    [self.shells removeObject:notification.object];
}

#pragma mark - 生命周期

// 退出拦截、最后窗口关闭退出、文件打开全部由框架 delegate 承接：
// 应用只在框架事件/通知上做自己的事，不再实现 applicationShouldTerminate。

- (void)appDidFinishLaunching:(NSNotification *)notification
{
    (void)notification;
    mote::perfMark("fenestra:did_finish_launch");
}

- (void)appWillTerminate:(NSNotification *)notification
{
    (void)notification;
    if (self.keyMonitor)
        [NSEvent removeMonitor:self.keyMonitor];
    self.keyMonitor = nil;
    [self.shells removeAllObjects];
}

@end

static MoteFenestraAppDelegate *gAppController = nil;

id<MoteFenestraAppRouting> MoteFenestraAppRouter(void)
{
    return gAppController;
}

static void ForceChineseUI(void)
{
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    id current = [defaults objectForKey:@"AppleLanguages"];
    NSString *first = [current isKindOfClass:NSArray.class] && [current count] > 0
        ? ((NSArray *)current)[0]
        : nil;
    if (first && [first isKindOfClass:NSString.class] && [first hasPrefix:@"zh"])
        return;
    [defaults setObject:@[ @"zh-Hans-CN", @"zh-Hans" ] forKey:@"AppleLanguages"];
}

int main(int argc, const char *argv[])
{
    mote::perfReset();
    mote::perfMark("fenestra:proc_entry");
    @autoreleasepool {
        ForceChineseUI();
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

        fns::kernel::RuntimeConfig config;
        config.window.title = "Mote";
        config.window.width = 1180;
        config.window.height = 820;
        // 首窗口先给一个空文档；EditorController 随后用稳定缓存页替换它。
        config.start_html = "<!doctype html><html><body></body></html>";

        // 关于页：只通过 AboutOptions 接入，不写自定义 AboutPage。
        config.about.app_version = MOTE_VERSION;
        config.about.build_number = std::to_string(MOTE_BUILD);
        NSString *logDir = [NSHomeDirectory()
            stringByAppendingPathComponent:@"Library/Logs/Mote"];
        config.about.diagnostics_path = logDir.UTF8String ?: "";
        config.about.brand.product_name = "Mote";
        config.about.brand.copyright = "© 2026 xiaotu · 小兔在线";
        config.about.update_status = [] { return CurrentAboutUpdateStatus(); };
        config.about.extensions.extra_fields = {
            {"版权", "© 2026 xiaotu · 小兔在线", ""},
            {"更新通道", "stable", ""},
            {"安装形态", "Fenestra 原生更新 / DMG 手动下载", ""},
        };
        config.about.extensions.links = {
            {"官网与下载", "https://dl.xiaotu.online/mote/"},
        };
        config.about.extensions.actions = {
            {"mote.check_updates", "检查更新…", "",
             [] { [[MoteUpdater sharedUpdater] checkForUpdatesFromMenu:nil]; }},
        };

        // 退出前拦未保存：框架默认流程负责找脏窗口/激活/确认/force 重入，
        // 应用只保留文案覆盖；dirty 判定仍来自 EditorController（经
        // set_window_dirty 推入）。不再用应用委托实现 applicationShouldTerminate。
        config.quit_guard.enabled = true;
        config.quit_guard.include_window_name = false;
        config.quit_guard.message = "有未保存的文档，确定退出吗？";
        config.quit_guard.confirm_label = "退出";
        config.quit_guard.cancel_label = "取消";

        gRuntime = std::make_unique<fns::kernel::Runtime>(
            config, fns::kernel::make_cocoa_platform());
        (void)gRuntime->enable_file_open_events();
        if (!gRuntime->initialize()) {
            std::fprintf(stderr, "MoteFenestra: initialize failed\n");
            return 1;
        }

        static MoteFenestraAppDelegate *delegate;
        delegate = [[MoteFenestraAppDelegate alloc] init];
        gAppController = delegate;
        [delegate bootWithStartupPaths:
            (argc > 1 ? @[ [NSString stringWithUTF8String:argv[1]] ] : @[])];
        // 路径一：动作只触发检查；检查结束后应用写回新状态并让框架重渲染。
        [[MoteUpdater sharedUpdater] setFenestraCheckCompletionHandler:^{
            if (!gRuntime)
                return;
            gRuntime->about().set_update_status(CurrentAboutUpdateStatus());
            gRuntime->refresh_about_window();
        }];
        [[MoteUpdater sharedUpdater] start];
        mote::perfMark("fenestra:window_shown");

        const int code = gRuntime->run();
        gRuntime.reset();
        return code;
    }
}
