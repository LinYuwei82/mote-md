#import "mote_fenestra_shell.h"

#import <WebKit/WebKit.h>

#import "dialogs.h"
#import "html_export.h"
#import "mote_fenestra_menus.h"
#import "mote_fenestra_page.h"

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
    MoteFenestraAfterSaveTerminate,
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
@property(nonatomic, copy) NSString *filePath;
@property(nonatomic, copy) NSString *lastDir;
@property(nonatomic, copy) NSString *lastText;
@property(nonatomic, copy) NSString *lastStatus;
@property(nonatomic, copy) NSString *afterSavePath;
@property(nonatomic, copy) NSString *afterSaveText;
@property(nonatomic) MoteFenestraAfterSave afterSave;
@property(nonatomic) BOOL saveAsRequested;
@property(nonatomic) BOOL followSystem;
@property(nonatomic) BOOL darkMode;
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

namespace {

// EditorHost → Fenestra Runtime 的适配层。只做「执行脚本 / 换页 / 系统能力」转发，
// 文档状态机与消息语义全部留在 core。
class FenestraHost final : public mote::EditorHost
{
public:
    FenestraHost(MoteFenestraShell *owner, fns::kernel::Runtime *runtime)
        : m_owner(owner), m_runtime(runtime) {}

    void evaluateJs(const std::string &script) override
    {
        [m_owner evaluateScript:script];
    }
    void loadPage(const std::string &baseDir) override
    {
        [m_owner loadPageInDirectory:baseDir];
    }
    void setClipboard(const std::string &text, const std::string &html) override
    {
        if (!html.empty()) {
            m_runtime->set_clipboard_html(html, text);
            return;
        }
        m_runtime->set_clipboard_text(text);
    }
    std::string clipboardText() override
    {
        const auto text = m_runtime->clipboard_text();
        return text ? *text : std::string();
    }
    bool clipboardImage(std::vector<std::uint8_t> *bytes, std::string *mime) override
    {
        const auto png = m_runtime->clipboard_image_png();
        if (!png || png->empty())
            return false;
        bytes->assign(png->begin(), png->end());
        if (mime)
            *mime = "image/png";
        return true;
    }
    void openExternal(const std::string &url) override { [m_owner openExternalUrl:url]; }
    void saveRequested(const std::string &text) override { [m_owner saveText:text]; }
    void openRequested() override { [m_owner openDocument]; }
    void dropReceived(const std::string &name, const std::string &text) override
    {
        [m_owner acceptDroppedName:name text:text];
    }
    void exportHtmlReady(const std::string &html) override { [m_owner htmlExportReady:html]; }
    void exportPdfRequested(const std::string &path) override
    {
        [m_owner requestPdfExport:path];
    }
    void exportPdfFailed(const std::string &message) override
    {
        [m_owner showStatus:[NSString stringWithUTF8String:message.c_str()]];
    }
    void fileDropRequested(const std::string &path) override { [m_owner openPathFromDrop:path]; }
    void statusMessage(const std::string &message) override
    {
        [m_owner showStatus:[NSString stringWithUTF8String:message.c_str()]];
    }
    void errorOccurred(const std::string &message) override
    {
        NSString *plain = [NSString stringWithUTF8String:message.c_str()];
        [m_owner showStatus:[NSString stringWithFormat:@"前端错误：%@", plain ?: @""]];
    }
    void ready() override { [m_owner pageBecameReady]; }
    void dirtyChanged(bool dirty) override
    {
        (void)dirty;
        [m_owner updateWindowTitle];
    }
    void viewStateChanged(const mote::ViewState &state) override
    {
        [m_owner applyViewState:state];
    }
    void statsChanged(int cjk, int words) override
    {
        if (KeyLogEnabled())
            std::fprintf(stderr, "NATIVE stats cjk=%d words=%d\n", cjk, words);
    }
    void logMessage(const std::string &message) override
    {
        if (KeyLogEnabled() || mote::perfEnabled())
            std::fprintf(stderr, "JSLOG %s\n", message.c_str());
    }

private:
    __unsafe_unretained MoteFenestraShell *m_owner;
    fns::kernel::Runtime *m_runtime;
};

} // namespace

@implementation MoteFenestraShell {
    fns::kernel::Runtime *_runtime;
    fns::kernel::WebView *_webview;
    std::size_t _windowIndex;
    std::unique_ptr<FenestraHost> _host;
    std::unique_ptr<mote::EditorController> _controller;
    NSUInteger _pageGeneration;
    MoteFenestraMessageBridge *_bridge;
    BOOL _tocOn;
    BOOL _sourceOn;
    double _lastZoom;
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
    _followSystem = YES;
    _lastZoom = 1.0;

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

    _host = std::make_unique<FenestraHost>(self, runtime);
    _controller = std::make_unique<mote::EditorController>(*_host);
    // 页面固定写缓存目录；根内换目录只改 <base>，不重载页面。
    _controller->setReadAccessRoot(NSHomeDirectory().UTF8String ?: "");
    _darkMode = [self systemIsDark];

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

#pragma mark - 脚本与页面

- (void)evaluateScript:(const std::string &)script
{
    _webview->eval(script);
}

- (void)loadPageInDirectory:(const std::string &)directory
{
    mote::perfMark("fenestra:loadpage_call");
    NSString *dir = directory.empty() ? @"" : [NSString stringWithUTF8String:directory.c_str()];
    // 开发态：MOTE_DEV_URL 指向 Vite dev server；生产（未设置）仍走 WritePage。
    NSString *dev = MoteFenestraDevPageUrl(dir ?: @"", _pageGeneration + 1, NO);
    if (dev) {
        ++_pageGeneration;
        if (KeyLogEnabled())
            std::fprintf(stderr, "NATIVE loadpage dev gen=%lu dir=%s\n",
                         (unsigned long)_pageGeneration, directory.c_str());
        _webview->load_url(dev.UTF8String);
        mote::perfMark("fenestra:navigate");
        return;
    }
    NSString *pagePath = MoteFenestraWritePage(dir ?: @"");
    if (!pagePath) {
        [self showStatus:@"页面生成失败"];
        return;
    }
    ++_pageGeneration;
    if (KeyLogEnabled())
        std::fprintf(stderr, "NATIVE loadpage gen=%lu dir=%s\n",
                     (unsigned long)_pageGeneration, directory.c_str());
    NSURLComponents *components = [NSURLComponents
        componentsWithURL:[NSURL fileURLWithPath:pagePath]
  resolvingAgainstBaseURL:NO];
    components.fragment = [NSString stringWithFormat:@"g%lu", (unsigned long)_pageGeneration];
    _webview->load_url(components.URL.absoluteString.UTF8String);
    mote::perfMark("fenestra:navigate");
}

- (void)handleScriptMessage:(NSDictionary *)body fragment:(NSString *)fragment
{
    // 页面代次防线：旧页面迟到的消息 fragment 对不上就丢弃。
    if (fragment.length > 0) {
        NSString *expected = [NSString stringWithFormat:@"g%lu",
                              (unsigned long)_pageGeneration];
        if (![fragment isEqualToString:expected]) {
            if (KeyLogEnabled())
                std::fprintf(stderr, "NATIVE drop stale message frag=%s expected=%s\n",
                             fragment.UTF8String, expected.UTF8String);
            return;
        }
    }
    NSData *data = [NSJSONSerialization dataWithJSONObject:body options:0 error:NULL];
    if (!data)
        return;
    const std::string json(static_cast<const char *>(data.bytes), data.length);
    _controller->handleMessage(json);
}

- (void)pageBecameReady
{
    mote::perfMark("fenestra:page_ready_cb");
    if (KeyLogEnabled())
        std::fprintf(stderr, "NATIVE ready gen=%llu\n",
                     (unsigned long long)_controller->pageGeneration());
    _webview->eval(mote::js::enableStatusBar("mac"));
    if (_lastStatus.length > 0)
        [self showStatus:_lastStatus];
    _webview->focus_webview();
    if (_webViewBridge)
        [_windowBridge makeFirstResponder:_webViewBridge];
    [self updateWindowTitle];
    [self updateMenuStates];

    const char *probe = std::getenv("MOTE_EVAL");
    if (probe && *probe) {
        _webview->eval_with_result(probe, [](const fns::kernel::EvalResult &result) {
            std::fprintf(stderr, "EVAL ok=%d value=%s error=%s\n", result.ok ? 1 : 0,
                         result.value.c_str(), result.error.c_str());
        });
    }
    [self runStartupCommandIfNeeded];

    // 诊断（MOTE_OPEN2=路径）：首屏就绪后再打开第二个文件，验证根内换目录
    // 走「只改 <base> + 注入正文」，不会重载页面（页面代次不增）。
    const char *open2 = std::getenv("MOTE_OPEN2");
    static BOOL open2Done = NO;
    if (open2 && *open2 && !open2Done) {
        open2Done = YES;
        NSString *target = [NSString stringWithUTF8String:open2];
        __weak MoteFenestraShell *weakSelf = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.6 * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{
                           [weakSelf openPath:target];
                       });
    }
}

// 诊断用（MOTE_COMMAND=save 等）：无法用键盘自动化触发菜单时，页面就绪后
// 按命令表执行一次指定命令。
- (void)runStartupCommandIfNeeded
{
    static BOOL done = NO;
    if (done)
        return;
    const char *raw = std::getenv("MOTE_COMMAND");
    if (!raw || !*raw)
        return;
    done = YES;

    NSString *name = [[[NSString stringWithUTF8String:raw]
        stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]]
        lowercaseString];
    const std::pair<const char *, mote::CommandId> table[] = {
        { "new", mote::CommandId::New },
        { "newwindow", mote::CommandId::NewWindow },
        { "open", mote::CommandId::Open },
        { "save", mote::CommandId::Save },
        { "saveas", mote::CommandId::SaveAs },
        { "exporthtml", mote::CommandId::ExportHtml },
        { "exportpdf", mote::CommandId::ExportPdf },
        { "toggletoc", mote::CommandId::ToggleToc },
        { "togglesource", mote::CommandId::ToggleSource },
        { "toggledark", mote::CommandId::ToggleDark },
        { "followsystem", mote::CommandId::FollowSystem },
        { "zoomin", mote::CommandId::ZoomIn },
        { "zoomout", mote::CommandId::ZoomOut },
        { "zoomreset", mote::CommandId::ZoomReset },
    };
    mote::CommandId id = mote::CommandId::Separator;
    bool found = false;
    for (const auto &entry : table) {
        if ([name isEqualToString:[NSString stringWithUTF8String:entry.first]]) {
            id = entry.second;
            found = true;
            break;
        }
    }
    if (!found)
        return;

    __weak MoteFenestraShell *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.7 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
                       [weakSelf performCommand:id];
                   });
}

- (void)handleNativeDropPaths:(const std::vector<std::string> &)paths
{
    if (!_controller->acceptsNativeFileDrop(paths))
        return;
    const bool handled = _controller->handleNativeFileDrop(paths);
    if (KeyLogEnabled()) {
        for (const std::string &path : paths)
            std::fprintf(stderr, "NATIVE drop %s -> %d\n", path.c_str(), handled ? 1 : 0);
    }
}

#pragma mark - 文档

- (NSString *)displayName
{
    return _filePath.length > 0 ? _filePath.lastPathComponent : @"未命名";
}

- (void)updateWindowTitle
{
    _windowBridge.title = [NSString stringWithFormat:@"%@ - Mote", [self displayName]];
    _windowBridge.documentEdited = _controller && _controller->dirty();
    if (_filePath.length > 0)
        [_windowBridge setRepresentedFilename:_filePath];
    if (KeyLogEnabled())
        std::fprintf(stderr, "NATIVE title=%s dirty=%d\n", _windowBridge.title.UTF8String,
                     _controller && _controller->dirty() ? 1 : 0);
}

- (void)openPath:(NSString *)path
{
    NSError *error = nil;
    NSString *text = [NSString stringWithContentsOfFile:path
                                               encoding:NSUTF8StringEncoding
                                                  error:&error];
    if (!text) {
        MoteAlert(@"无法打开",
                  [NSString stringWithFormat:@"读取文件失败：\n%@\n%@", path,
                                             error.localizedDescription ?: @""]);
        return;
    }
    if ([text hasPrefix:@"\uFEFF"])
        text = [text substringFromIndex:1];
    mote::perfMark("fenestra:file_read_done");

    _filePath = path;
    _lastDir = path.stringByDeletingLastPathComponent;
    _lastText = text;
    _controller->setMarkdown(text.UTF8String, _lastDir.UTF8String);
    [self updateWindowTitle];
    if (KeyLogEnabled())
        std::fprintf(stderr, "NATIVE open %s\n", path.UTF8String);
    [self showStatus:[NSString stringWithFormat:@"已打开：%@", path]];
}

- (BOOL)isShowingPath:(NSString *)path
{
    if (_filePath.length == 0 || path.length == 0)
        return NO;
    NSString *a = [_filePath stringByReplacingOccurrencesOfString:@"\\" withString:@"/"]
                      .lowercaseString;
    NSString *b = [path stringByReplacingOccurrencesOfString:@"\\" withString:@"/"]
                      .lowercaseString;
    return [a isEqualToString:b];
}

- (void)openDocument
{
    if (![self prepareForReplace:MoteFenestraAfterSaveOpenDialog path:nil])
        return;
    NSString *dir = _lastDir.length > 0 ? _lastDir : NSHomeDirectory();
    NSString *path = MoteOpenMarkdownPanel(dir);
    if (path.length > 0)
        [self openPath:path];
}

- (void)openPathFromDrop:(const std::string &)path
{
    NSString *target = [NSString stringWithUTF8String:path.c_str()];
    if (target.length == 0)
        return;
    [(id<MoteFenestraAppRouting>)NSApp.delegate openRequestedPath:target];
}

- (void)acceptDroppedName:(const std::string &)name text:(const std::string &)text
{
    (void)name;
    NSString *dropped = [NSString stringWithUTF8String:text.c_str()] ?: @"";
    if (![self prepareForReplace:MoteFenestraAfterSaveDropText path:nil text:dropped])
        return;
    [self loadDroppedText:text];
}

- (void)loadDroppedText:(const std::string &)text
{
    _filePath = nil;
    _lastText = [NSString stringWithUTF8String:text.c_str()] ?: @"";
    _controller->setMarkdown(text, "");
    [self updateWindowTitle];
    [self showStatus:@"已载入拖入的文档（未关联磁盘路径，保存时会询问位置）"];
}

- (void)newDocument
{
    if (![self prepareForReplace:MoteFenestraAfterSaveNewDocument path:nil])
        return;
    [self startNewDocument];
}

- (void)startNewDocument
{
    _filePath = nil;
    _lastText = @"";
    _saveAsRequested = NO;
    _controller->newDocument();
    [self updateWindowTitle];
    [self showStatus:@"已新建空白文档（未命名，保存时会询问位置）"];
}

- (void)beginSaveAs:(BOOL)saveAs
{
    _saveAsRequested = saveAs;
    _controller->requestSnapshot();
}

- (void)saveText:(const std::string &)text
{
    const BOOL wantsSaveAs = _saveAsRequested;
    _saveAsRequested = NO;

    NSString *content = [NSString stringWithUTF8String:text.c_str()] ?: @"";
    NSString *path = _filePath;
    if (path.length == 0 || wantsSaveAs) {
        NSString *dir = _lastDir.length > 0 ? _lastDir : NSHomeDirectory();
        NSString *suggested = path.length > 0
            ? path
            : [dir stringByAppendingPathComponent:@"未命名.md"];
        const char *forced = std::getenv("MOTE_SAVE_AS");
        if (forced && *forced) {
            path = [NSString stringWithUTF8String:forced];
        } else {
            path = MoteSavePanel(@"另存为", suggested, @"md");
        }
        if (path.length == 0) {
            [self resetAfterSave];
            return;
        }
        if (path.pathExtension.length == 0)
            path = [path stringByAppendingPathExtension:@"md"];
    }

    NSData *data = [content dataUsingEncoding:NSUTF8StringEncoding];
    NSError *error = nil;
    if (![data writeToFile:path options:NSDataWritingAtomic error:&error]) {
        MoteAlert(@"保存失败",
                  [NSString stringWithFormat:@"无法写入文件：\n%@\n%@", path,
                                             error.localizedDescription ?: @""]);
        [self resetAfterSave];
        return;
    }

    _filePath = path;
    _lastDir = path.stringByDeletingLastPathComponent;
    _lastText = content;
    _controller->notifySaved(text);
    _controller->setBaseDir(_lastDir.UTF8String);
    [self updateWindowTitle];
    if (KeyLogEnabled())
        std::fprintf(stderr, "NATIVE save %s bytes=%lu\n", path.UTF8String,
                     (unsigned long)[content lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
    [self showStatus:[NSString stringWithFormat:@"已保存：%@", path]];
    [self runAfterSave];
}

- (BOOL)prepareForReplace:(MoteFenestraAfterSave)after path:(NSString *)path
{
    return [self prepareForReplace:after path:path text:nil];
}

- (BOOL)prepareForReplace:(MoteFenestraAfterSave)after
                     path:(NSString *)path
                     text:(NSString *)text
{
    if (!_controller->dirty())
        return YES;

    const MoteSaveChoice choice = MoteConfirmUnsaved([self displayName]);
    if (choice == MoteSaveChoiceCancel)
        return NO;
    if (choice == MoteSaveChoiceDiscard)
        return YES;

    _afterSave = after;
    _afterSavePath = path;
    _afterSaveText = text;
    _controller->requestSnapshot();
    return NO;
}

- (void)runAfterSave
{
    const MoteFenestraAfterSave after = _afterSave;
    NSString *path = _afterSavePath;
    NSString *text = _afterSaveText;
    [self resetAfterSave];

    switch (after) {
    case MoteFenestraAfterSaveOpenDialog:
        [self openDocument];
        break;
    case MoteFenestraAfterSaveOpenPath:
        if (path.length > 0)
            [self openPath:path];
        break;
    case MoteFenestraAfterSaveNewDocument:
        [self startNewDocument];
        break;
    case MoteFenestraAfterSaveClose:
        [_windowBridge performClose:nil];
        break;
    case MoteFenestraAfterSaveTerminate:
        [NSApp terminate:nil];
        break;
    case MoteFenestraAfterSaveExportPdf:
        [self exportPdf];
        break;
    case MoteFenestraAfterSaveDropText:
        [self loadDroppedText:text.UTF8String ? std::string(text.UTF8String) : std::string()];
        break;
    case MoteFenestraAfterSaveNone:
        break;
    }
}

- (void)resetAfterSave
{
    _afterSave = MoteFenestraAfterSaveNone;
    _afterSavePath = nil;
    _afterSaveText = nil;
}

#pragma mark - 导出

- (void)exportPdf
{
    if (_filePath.length == 0) {
        _saveAsRequested = YES;
        _afterSave = MoteFenestraAfterSaveExportPdf;
        _controller->requestSnapshot();
        return;
    }
    NSString *suggested = [_filePath.stringByDeletingPathExtension
        stringByAppendingPathExtension:@"pdf"];
    const char *forced = std::getenv("MOTE_PDF_AS");
    NSString *path = forced && *forced
        ? [NSString stringWithUTF8String:forced]
        : MoteSavePanel(@"导出 PDF", suggested, @"pdf");
    if (path.length == 0)
        return;
    if (path.pathExtension.length == 0)
        path = [path stringByAppendingPathExtension:@"pdf"];
    [self showStatus:@"正在导出 PDF…"];
    _controller->requestExportPdf(path.UTF8String);
}

- (void)requestPdfExport:(const std::string &)path
{
    NSString *target = [NSString stringWithUTF8String:path.c_str()] ?: @"";
    __weak MoteFenestraShell *weakSelf = self;
    const bool accepted = _runtime->export_pdf(
        path, [weakSelf, target](const fns::kernel::PdfExportResult &result) {
          MoteFenestraShell *shell = weakSelf;
          if (!shell)
              return;
          if (result.ok) {
              [shell showStatus:[NSString stringWithFormat:@"已导出到 %@", target]];
          } else {
              NSString *reason = result.error.empty()
                  ? @"导出失败"
                  : [NSString stringWithUTF8String:result.error.c_str()];
              [shell showStatus:reason];
              MoteAlert(@"导出失败", reason);
          }
        },
        _windowIndex);
    if (!accepted)
        [self showStatus:@"当前平台不支持 PDF 导出"];
}

- (void)htmlExportReady:(const std::string &)html
{
    NSString *content = [NSString stringWithUTF8String:html.c_str()] ?: @"";
    NSString *suggested = nil;
    if (_filePath.length > 0) {
        suggested = [_filePath.stringByDeletingPathExtension
            stringByAppendingPathExtension:@"html"];
    } else {
        NSString *dir = _lastDir.length > 0 ? _lastDir : NSHomeDirectory();
        suggested = [dir stringByAppendingPathComponent:@"未命名.html"];
    }
    const char *forced = std::getenv("MOTE_EXPORT_AS");
    NSString *path = forced && *forced
        ? [NSString stringWithUTF8String:forced]
        : MoteSavePanel(@"导出 HTML", suggested, @"html");
    if (path.length == 0)
        return;
    if (path.pathExtension.length == 0)
        path = [path stringByAppendingPathExtension:@"html"];

    int missing = 0;
    NSString *inlined = MoteInlineLocalImages(content, _lastDir, &missing);
    NSData *data = [inlined dataUsingEncoding:NSUTF8StringEncoding];
    NSError *error = nil;
    if (![data writeToFile:path options:NSDataWritingAtomic error:&error]) {
        MoteAlert(@"导出失败",
                  [NSString stringWithFormat:@"无法写入文件：\n%@\n%@", path,
                                             error.localizedDescription ?: @""]);
        return;
    }
    const double kb = static_cast<double>(data.length) / 1024.0;
    if (missing > 0) {
        [self showStatus:[NSString stringWithFormat:@"已导出 %@（%.0f KB），%d 张图片读取失败",
                                                   path, kb, missing]];
    } else {
        [self showStatus:[NSString stringWithFormat:@"已导出 %@（%.0f KB）", path, kb]];
    }
}

#pragma mark - 链接与状态

- (void)showStatus:(NSString *)text
{
    if (text.length == 0)
        return;
    _lastStatus = text;
    if (_controller && _controller->pageReady() && _webview) {
        _windowBridge.subtitle = @"";
        _webview->eval(mote::js::statusMessage(text.UTF8String));
        return;
    }
    _windowBridge.subtitle = text;
}

- (void)openExternalUrl:(const std::string &)rawUrl
{
    NSString *href = [[NSString stringWithUTF8String:rawUrl.c_str()]
        stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (href.length == 0)
        return;
    if ([href hasPrefix:@"#"]) {
        [self showStatus:[NSString stringWithFormat:@"锚点链接 %@ 暂不支持（还没有标题锚点）", href]];
        return;
    }

    NSURL *url = [NSURL URLWithString:href];
    NSString *scheme = url.scheme.lowercaseString;
    if ([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"]
        || [scheme isEqualToString:@"mailto"]) {
        if (![[NSWorkspace sharedWorkspace] openURL:url])
            [self showStatus:[NSString stringWithFormat:@"无法打开链接：%@", href]];
        return;
    }

    NSString *target = nil;
    if ([scheme isEqualToString:@"file"]) {
        target = url.path;
    } else if (scheme.length == 0) {
        NSString *decoded = href.stringByRemovingPercentEncoding ?: href;
        if ([decoded hasPrefix:@"/"]) {
            target = decoded;
        } else {
            target = [_lastDir stringByAppendingPathComponent:decoded];
        }
    } else {
        [self showStatus:[NSString stringWithFormat:@"不支持打开的链接类型：%@", href]];
        return;
    }

    if (target.length == 0 || ![[NSFileManager defaultManager] fileExistsAtPath:target]) {
        MoteAlert(@"链接目标不存在",
                  [NSString stringWithFormat:@"找不到链接指向的文件：\n%@", href]);
        return;
    }
    if (mote::isMarkdownPath(target.UTF8String)) {
        if ([self prepareForReplace:MoteFenestraAfterSaveOpenPath path:target])
            [self openPath:target];
        return;
    }
    [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:target]];
}

#pragma mark - 视图状态与菜单

- (void)applyViewState:(const mote::ViewState &)state
{
    _tocOn = state.toc;
    _sourceOn = state.source;
    [self updateMenuStates];
    if (KeyLogEnabled())
        std::fprintf(stderr, "NATIVE view toc=%d source=%d zoom=%.2f\n", state.toc ? 1 : 0,
                     state.source ? 1 : 0, state.zoom);
    if (std::abs(state.zoom - _lastZoom) > 0.001) {
        _lastZoom = state.zoom;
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
    setState(mote::CommandId::ToggleToc, _tocOn);
    setState(mote::CommandId::ToggleSource, _sourceOn);
    setState(mote::CommandId::ToggleDark, _darkMode);
    setState(mote::CommandId::FollowSystem, _followSystem);

    NSMenuItem *pdf = items[@(static_cast<NSInteger>(mote::CommandId::ExportPdf))];
    pdf.enabled = !_sourceOn;
}

- (BOOL)systemIsDark
{
    NSAppearanceName name = [NSApp.effectiveAppearance
        bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]];
    return [name isEqualToString:NSAppearanceNameDarkAqua];
}

- (void)applyTheme
{
    if (_followSystem)
        _darkMode = [self systemIsDark];
    _controller->setTheme(_darkMode ? "dark" : "light");
    [self updateMenuStates];
}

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

    switch (command) {
    case mote::CommandId::New:
        [self newDocument];
        return;
    case mote::CommandId::NewWindow:
        [(id<MoteFenestraAppRouting>)NSApp.delegate openNewWindow];
        return;
    case mote::CommandId::Open:
        [self openDocument];
        return;
    case mote::CommandId::Save:
        [self beginSaveAs:NO];
        return;
    case mote::CommandId::SaveAs:
        [self beginSaveAs:YES];
        return;
    case mote::CommandId::ExportHtml:
        _controller->requestExportHtml([self displayName].UTF8String);
        return;
    case mote::CommandId::ExportPdf:
        if (_sourceOn) {
            [self showStatus:@"源码模式下不能导出 PDF，先退出源码模式"];
            return;
        }
        [self exportPdf];
        return;
    case mote::CommandId::Undo:
        _controller->undo();
        return;
    case mote::CommandId::Redo:
        _controller->redo();
        return;
    // 剪切/复制/粘贴/全选：普通选区交给 WKWebView 标准编辑通道；跨块选区
    // 由页面算内容，走 core 的 clipboardCommand。
    case mote::CommandId::Cut:
        if (_controller->crossSelection()) {
            _controller->clipboardCommand("cut");
            return;
        }
        _runtime->perform_standard_edit(fns::kernel::StandardEditCommand::Cut, _windowIndex);
        return;
    case mote::CommandId::Copy:
        if (_controller->crossSelection()) {
            _controller->clipboardCommand("copy");
            return;
        }
        _runtime->perform_standard_edit(fns::kernel::StandardEditCommand::Copy, _windowIndex);
        return;
    case mote::CommandId::Paste:
        _runtime->perform_standard_edit(fns::kernel::StandardEditCommand::Paste, _windowIndex);
        return;
    case mote::CommandId::SelectAll:
        _runtime->perform_standard_edit(fns::kernel::StandardEditCommand::SelectAll,
                                        _windowIndex);
        return;
    case mote::CommandId::ToggleToc:
        _controller->toggleToc();
        return;
    case mote::CommandId::ToggleSource:
        _controller->toggleSource();
        return;
    case mote::CommandId::ToggleDark:
        _followSystem = NO;
        _darkMode = !_darkMode;
        [self applyTheme];
        return;
    case mote::CommandId::FollowSystem:
        _followSystem = YES;
        [self applyTheme];
        return;
    case mote::CommandId::ZoomIn:
        _controller->zoomBy(1);
        return;
    case mote::CommandId::ZoomOut:
        _controller->zoomBy(-1);
        return;
    case mote::CommandId::ZoomReset:
        _controller->resetZoom();
        return;
    default:
        break;
    }

    if (spec && !spec->formatAction.empty()) {
        _controller->applyFormat(spec->formatAction);
        return;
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

#pragma mark - 生命周期

- (BOOL)applicationShouldTerminate
{
    if (!_controller->dirty())
        return YES;
    const MoteSaveChoice choice = MoteConfirmUnsaved([self displayName]);
    if (choice == MoteSaveChoiceCancel)
        return NO;
    if (choice == MoteSaveChoiceDiscard)
        return YES;
    _afterSave = MoteFenestraAfterSaveTerminate;
    _controller->requestSnapshot();
    return NO;
}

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
    _afterSave = MoteFenestraAfterSaveClose;
    _controller->requestSnapshot();
    return NO;
}

@end
