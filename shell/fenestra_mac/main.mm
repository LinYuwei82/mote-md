#import <Cocoa/Cocoa.h>

#import "mote_fenestra_menus.h"
#import "mote_fenestra_shell.h"
#import "updater.h"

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

} // namespace

@interface MoteFenestraAppDelegate : NSObject <NSApplicationDelegate, MoteFenestraAppRouting>
@property(nonatomic, strong) NSMutableArray<MoteFenestraShell *> *shells;
@property(nonatomic, strong) id keyMonitor;
@property(nonatomic) BOOL launched;
@property(nonatomic) BOOL forceTerminate;
@property(nonatomic, copy) NSArray<NSString *> *pendingPaths;
- (void)bootWithStartupPaths:(NSArray<NSString *> *)paths;
- (void)performCommandTag:(NSInteger)tag;
- (MoteFenestraShell *)keyShell;
- (void)installUpdateMenuItem;
- (MoteFenestraShell *)createShellWithPending:(NSString *)path index:(std::size_t)index;
- (MoteFenestraShell *)openNewWindowWithPath:(NSString *)path;
@end

@implementation MoteFenestraAppDelegate

- (instancetype)init
{
    self = [super init];
    if (self) {
        _shells = [NSMutableArray array];
        _pendingPaths = @[];
        [NSNotificationCenter.defaultCenter
            addObserver:self
               selector:@selector(shellWindowWillClose:)
                   name:MoteFenestraWindowWillCloseNotification
                 object:nil];
    }
    return self;
}

- (void)bootWithStartupPaths:(NSArray<NSString *> *)paths
{
    // 菜单：唯一来源 core/command_table，经 Fenestra 的 Menu 模型落到 NSMenu。
    gRuntime->set_menu_bar(MoteFenestraBuildMenu());
    MoteFenestraApplyAccelerators(NSApp.mainMenu, MoteFenestraMenuIndex());
    [self installUpdateMenuItem];
    if (std::getenv("MOTE_KEYLOG"))
        MoteFenestraDumpMenu(NSApp.mainMenu);

    __unsafe_unretained MoteFenestraAppDelegate *unsafeSelf = self;
    gRuntime->events().subscribe("menu.command", [unsafeSelf](std::string_view payload) {
        MoteFenestraAppDelegate *delegate = unsafeSelf;
        const int tag = std::atoi(std::string(payload).c_str());
        if (tag > 0)
            [delegate performCommandTag:tag];
    });

    [self installKeyMonitor];
    self.launched = YES;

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

// 「检查更新…」只在平台层（mac 放应用菜单）。Fenestra 的主菜单首项是应用菜单，
// 目前只有「退出」，这里把检查更新插到它前面并补一条分隔线。
- (void)installUpdateMenuItem
{
    NSMenuItem *appItem = NSApp.mainMenu.itemArray.firstObject;
    NSMenu *appMenu = appItem.submenu;
    if (!appMenu)
        return;
    NSMenuItem *check = [[NSMenuItem alloc] initWithTitle:@"检查更新…"
                                                   action:@selector(checkForUpdatesFromMenu:)
                                            keyEquivalent:@""];
    check.target = [MoteUpdater sharedUpdater];
    [appMenu insertItem:check atIndex:0];
    [appMenu insertItem:[NSMenuItem separatorItem] atIndex:1];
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

- (void)applicationDidFinishLaunching:(NSNotification *)notification
{
    (void)notification;
    mote::perfMark("fenestra:did_finish_launch");
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender
{
    (void)sender;
    return YES;
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender
{
    (void)sender;
    // 用户已确认退出：不再拦截，直接放行。
    if (self.forceTerminate)
        return NSTerminateNow;

    // 任一窗口有未保存修改就先拦下（dirty 语义与 documentEdited 同源，
    // 都来自 EditorController）。这里不问保存/不保存，只给一次取消机会。
    MoteFenestraShell *dirtyShell = nil;
    for (MoteFenestraShell *shell in [self.shells copy]) {
        if ([shell isDirty]) {
            dirtyShell = shell;
            break;
        }
    }
    if (!dirtyShell)
        return NSTerminateNow;

    [dirtyShell show];
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = @"有未保存的文档，确定退出吗？";
    [alert addButtonWithTitle:@"退出"];
    [alert addButtonWithTitle:@"取消"];
    if ([alert runModal] != NSAlertFirstButtonReturn)
        return NSTerminateCancel;

    // 确认后置 force，再走一次终止流程；第二次由上面的分支直接返回 Now。
    self.forceTerminate = YES;
    dispatch_async(dispatch_get_main_queue(), ^{
        [NSApp terminate:nil];
    });
    return NSTerminateCancel;
}

- (void)application:(NSApplication *)application openFiles:(NSArray<NSString *> *)paths
{
    (void)application;
    for (NSString *path in paths) {
        if (path.length == 0)
            continue;
        if (self.launched)
            [self openRequestedPath:path];
        else
            self.pendingPaths = [self.pendingPaths arrayByAddingObject:path];
    }
}

- (void)applicationWillTerminate:(NSNotification *)notification
{
    (void)notification;
    if (self.keyMonitor)
        [NSEvent removeMonitor:self.keyMonitor];
    self.keyMonitor = nil;
    [self.shells removeAllObjects];
}

@end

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

        gRuntime = std::make_unique<fns::kernel::Runtime>(
            config, fns::kernel::make_cocoa_platform());
        (void)gRuntime->enable_file_open_events();
        if (!gRuntime->initialize()) {
            std::fprintf(stderr, "MoteFenestra: initialize failed\n");
            return 1;
        }

        static MoteFenestraAppDelegate *delegate;
        delegate = [[MoteFenestraAppDelegate alloc] init];
        NSApp.delegate = delegate;
        [delegate bootWithStartupPaths:
            (argc > 1 ? @[ [NSString stringWithUTF8String:argv[1]] ] : @[])];
        [[MoteUpdater sharedUpdater] start];
        mote::perfMark("fenestra:window_shown");

        const int code = gRuntime->run();
        gRuntime.reset();
        return code;
    }
}
