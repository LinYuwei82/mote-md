#pragma once

#import <Cocoa/Cocoa.h>

#include <cstddef>
#include <memory>

namespace fns::kernel {
class Runtime;
}

namespace mote {
class EditorController;
}

extern NSNotificationName const MoteFenestraWindowWillCloseNotification;

// 应用级路由：新窗口与外部打开请求由 AppDelegate 统一分配到窗口实例。
@protocol MoteFenestraAppRouting <NSObject>
- (void)openNewWindow;
- (void)openRequestedPath:(NSString *)path;
@end

// 应用级路由入口。Fenestra 拥有 NSApp.delegate（退出拦截与文件打开都挂在那里），
// 应用不再占用 delegate，因此路由对象单独暴露给窗口外壳。
id<MoteFenestraAppRouting> MoteFenestraAppRouter(void);

// Step 1 的 Fenestra macOS 外壳：窗口/菜单/对话框交给 Fenestra 的 Cocoa 后端，
// 文档与页面状态机仍然是 core 的 EditorController。旧 shell/mac 原样保留。
//
// 五个不变量的落点：
//   1. 页面代次：页面 URL 带 #gN，WKScriptMessage 的 frameInfo.request.URL.fragment
//      与外壳记录的代次比对，旧页迟到消息直接丢弃（与旧壳同一思路）。
//   2. ready 前缓存：EditorController 自己负责，这里不碰。
//   3. 稳定页面目录 + 作用域：页面固定写 ~/Library/Caches/MoteFenestra；
//      换目录只改 <base>（Fenestra 的 loadRequest 实测可读 base 指向的目录）。
//   4. 脏标记：EditorController 的 dirty 同步到 NSWindow.documentEdited。
//   5. 复制/剪切：菜单命令先问 crossSelection，普通选区交给 WKWebView 标准编辑通道，
//      页面算好的内容仍经 clipboardWrite 消息由原生写系统剪贴板。
@interface MoteFenestraShell : NSObject <NSWindowDelegate>

- (instancetype)initWithRuntime:(fns::kernel::Runtime *)runtime
                    windowIndex:(std::size_t)index
                    pendingFile:(NSString *)path;

- (void)show;
- (void)openPath:(NSString *)path;

// 应用级快捷键监视器转发：返回 nil 表示已消费。
- (NSEvent *)interceptKeyDown:(NSEvent *)event;

- (void)performCommandWithTag:(NSInteger)tag;
- (void)updateMenuStates;

- (BOOL)isShowingPath:(NSString *)path;

@property(nonatomic, readonly) NSWindow *nativeWindow;

@end
