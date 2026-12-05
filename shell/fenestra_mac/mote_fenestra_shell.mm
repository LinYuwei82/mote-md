#import "mote_fenestra_shell.h"

#import <WebKit/WebKit.h>

#import "dialogs.h"
#import "html_export.h"
#import "mote_fenestra_menus.h"
#import "mote_fenestra_page.h"
#import "pdf_export.h"
#import "window_session_mac.h"

#include "core/command_table.h"
#include "core/editor_controller.h"
#include "core/js_bridge.h"
#include "core/paths.h"
#include "core/perf.h"

#include "fns/kernel/platform.h"
#include "fns/kernel/runtime.h"
#include "fns/kernel/webview.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

NSNotificationName const MoteFenestraWindowWillCloseNotification =
    @"MoteFenestraWindowWillClose";

typedef NS_ENUM(NSInteger, MoteFenestraAfterSave) {
    MoteFenestraAfterSaveNone = 0,
    MoteFenestraAfterSaveOpenDialog,
    MoteFenestraAfterSaveOpenPath,
    MoteFenestraAfterSaveNewDocument,
    MoteFenestraAfterSaveClose,
    MoteFenestraAfterSaveExportPdf,
    MoteFenestraAfterSaveDropText,
};

namespace {

BOOL KeyLogEnabled(void) { return std::getenv("MOTE_KEYLOG") != nullptr; }

WKWebView *FindWebView(NSView *view)
{
    if ([view isKindOfClass:[WKWebView class]])
        return (WKWebView *)view;
    for (NSView *sub in view.subviews) {
        WKWebView *found = FindWebView(sub);
        if (found)
            return found;
    }
    return nil;
}

// Runtime 不暴露 NSWindow / WKWebView；按创建顺序在 NSApp.windows 里找带 WebView 的窗口。
// 这是 Step 1 对 Fenestra 抽象缺口的显式适配（见验证记录）。
NSWindow *HostWindowForIndex(std::size_t index)
{
    NSMutableArray<NSWindow *> *hosts = [NSMutableArray array];
    for (NSWindow *window in NSApp.windows) {
        if (window.contentView && FindWebView(window.contentView))
            [hosts addObject:window];
    }
    if (index < hosts.count)
        return hosts[index];
    return hosts.lastObject;
}

} // namespace

@interface MoteFenestraShell () <NSWindowDelegate>
@property(nonatomic, strong) NSWindow *windowBridge;
@property(nonatomic, strong) WKWebView *webViewBridge;
@property(nonatomic, strong) MoteDocumentSession *document;
@property(nonatomic, strong) MoteViewPreferences *view;
@property(nonatomic, strong) MoteSaveContinuation *after;
@property(nonatomic, copy) NSString *lastStatus;

- (instancetype)initWithRuntime:(fns::kernel::Runtime *)runtime
                    windowIndex:(std::size_t)index
                    pendingFile:(NSString *)path;
- (void)show;
- (void)openPath:(NSString *)path;
- (BOOL)isShowingPath:(NSString *)path;
- (void)performCommandWithTag:(NSInteger)tag;
- (void)updateMenuStates;
- (NSEvent *)interceptKeyDown:(NSEvent *)event;

- (void)evaluateScript:(const std::string &)script;
- (void)loadPageInDirectory:(const std::string &)directory;
- (void)openExternalUrl:(const std::string &)url;
- (void)saveText:(const std::string &)text;
- (void)openDocument;
- (void)acceptDroppedName:(const std::string &)name text:(const std::string &)text;
- (void)htmlExportReady:(const std::string &)html;
- (void)requestPdfExport:(const std::string &)path;
- (void)openPathFromDrop:(const std::string &)path;
- (void)showStatus:(NSString *)text;
- (void)pageBecameReady;
- (void)updateWindowTitle;
- (void)applyViewState:(const mote::ViewState &)state;
- (void)handleNativeDropPaths:(const std::vector<std::string> &)paths;
- (void)runStartupCommandIfNeeded;
- (void)handleScriptMessage:(NSDictionary *)body fragment:(NSString *)fragment;

- (NSString *)displayName;
- (void)newDocument;
- (void)startNewDocument;
- (void)beginSaveAs:(BOOL)saveAs;
- (BOOL)prepareForReplace:(MoteFenestraAfterSave)after path:(NSString *)path;
- (BOOL)prepareForReplace:(MoteFenestraAfterSave)after
                     path:(NSString *)path
                     text:(NSString *)text;
- (void)loadDroppedText:(const std::string &)text;
- (void)runAfterSave;
- (void)resetAfterSave;
- (void)exportPdf;

- (BOOL)systemIsDark;
- (void)applyTheme;
- (void)performCommand:(mote::CommandId)command;
- (BOOL)performDocumentCommand:(mote::CommandId)command;
- (BOOL)performEditCommand:(mote::CommandId)command;
- (BOOL)performViewCommand:(mote::CommandId)command;

- (void)windowWillClose:(NSNotification *)notification;
- (void)windowDidBecomeKey:(NSNotification *)notification;
- (BOOL)windowShouldClose:(NSWindow *)sender;
@end

// 单独成对象：WKUserContentController 强引用 handler，宿主只被弱引用。
@interface MoteFenestraMessageBridge : NSObject <WKScriptMessageHandler>
@property(nonatomic, weak) MoteFenestraShell *shell;
@end

@implementation MoteFenestraMessageBridge
- (void)userContentController:(WKUserContentController *)controller
      didReceiveScriptMessage:(WKScriptMessage *)message
{
    (void)controller;
    MoteFenestraShell *shell = self.shell;
    if (!shell || ![message.body isKindOfClass:[NSDictionary class]])
        return;
    NSString *fragment = message.frameInfo.request.URL.fragment;
    [shell handleScriptMessage:(NSDictionary *)message.body fragment:fragment];
}
@end

#include "mote_fenestra_host.inc"

@implementation MoteFenestraShell {
    fns::kernel::Runtime *_runtime;
    fns::kernel::WebView *_webview;
    std::size_t _windowIndex;
    std::unique_ptr<FenestraHost> _host;
    std::unique_ptr<mote::EditorController> _controller;
    NSUInteger _pageGeneration;
    MoteFenestraMessageBridge *_bridge;
}

- (instancetype)initWithRuntime:(fns::kernel::Runtime *)runtime
                    windowIndex:(std::size_t)index
                    pendingFile:(NSString *)path
{
    self = [super init];
    if (!self)
        return nil;

    _runtime = runtime;
    _windowIndex = index;
    _pageGeneration = 0;
    _document = [[MoteDocumentSession alloc] init];
    _view = [[MoteViewPreferences alloc] init];
    _after = [[MoteSaveContinuation alloc] init];

    _windowBridge = HostWindowForIndex(index);
    if (!_windowBridge) {
        NSLog(@"MoteFenestra: 找不到窗口 %zu", index);
        return nil;
    }
    _windowBridge.delegate = self;
    _windowBridge.releasedWhenClosed = NO;
    _windowBridge.minSize = NSMakeSize(760, 520);

    _webview = runtime->webview_at(index);
    if (!_webview) {
        NSLog(@"MoteFenestra: 找不到 WebView %zu", index);
        return nil;
    }
    _webViewBridge = FindWebView(_windowBridge.contentView);
    if (_webViewBridge) {
        _bridge = [[MoteFenestraMessageBridge alloc] init];
        _bridge.shell = self;
        [_webViewBridge.configuration.userContentController
            addScriptMessageHandler:_bridge
                               name:@"mote"];
    } else {
        NSLog(@"MoteFenestra: 窗口内没有 WKWebView，消息通道不可用");
    }

    _host = std::make_unique<FenestraHost>(self, runtime, index);
    _controller = std::make_unique<mote::EditorController>(*_host);
    // 页面固定写缓存目录；根内换目录只改 <base>，不重载页面。
    _controller->setReadAccessRoot(NSHomeDirectory().UTF8String ?: "");
    _view.dark = [self systemIsDark];

    __weak MoteFenestraShell *weakSelf = self;
    _webview->set_file_drop_handler([weakSelf](std::vector<std::string> paths) {
        MoteFenestraShell *shell = weakSelf;
        if (!shell)
            return;
        [shell handleNativeDropPaths:paths];
    });

    [self applyTheme];
    if (path.length > 0)
        [self openPath:path];
    else
        _controller->setMarkdown("", "");
    [self updateWindowTitle];
    return self;
}

- (void)dealloc
{
    if (_webViewBridge) {
        [_webViewBridge.configuration.userContentController
            removeScriptMessageHandlerForName:@"mote"];
    }
    if (_webview)
        _webview->set_file_drop_handler(nullptr);
}

- (NSWindow *)nativeWindow { return _windowBridge; }

- (void)show
{
    [_windowBridge makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

#include "mote_fenestra_page.inc"
#include "mote_fenestra_document.inc"
#include "mote_fenestra_export.inc"
#include "mote_fenestra_links.inc"
#include "mote_fenestra_view.inc"
#include "mote_fenestra_commands.inc"

#pragma mark - 生命周期

- (void)windowWillClose:(NSNotification *)notification
{
    (void)notification;
    [NSNotificationCenter.defaultCenter
        postNotificationName:MoteFenestraWindowWillCloseNotification
                      object:self];
}

- (void)windowDidBecomeKey:(NSNotification *)notification
{
    (void)notification;
    [self updateMenuStates];
}

- (BOOL)windowShouldClose:(NSWindow *)sender
{
    (void)sender;
    if (!_controller->dirty())
        return YES;
    const MoteSaveChoice choice = MoteConfirmUnsaved([self displayName]);
    if (choice == MoteSaveChoiceCancel)
        return NO;
    if (choice == MoteSaveChoiceDiscard)
        return YES;
    _after.action = MoteFenestraAfterSaveClose;
    _controller->requestSnapshot();
    return NO;
}

@end
