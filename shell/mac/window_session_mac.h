#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

// 当前文档的路径、目录与最近正文。文件 I/O 与未保存确认仍由窗口控制器负责。
@interface MoteDocumentSession : NSObject
@property(nonatomic, copy, nullable) NSString *path;
@property(nonatomic, copy, nullable) NSString *directory;
@property(nonatomic, copy) NSString *lastText;
@property(nonatomic) BOOL saveAsRequested;
@end

// 原生菜单和主题所需的页面快照。
@interface MoteViewPreferences : NSObject
@property(nonatomic) BOOL toc;
@property(nonatomic) BOOL source;
@property(nonatomic) BOOL followSystem;
@property(nonatomic) BOOL dark;
@property(nonatomic) double lastZoom;
@end

// 保存当前文档之后要执行的动作；action 的枚举由各窗口壳定义。
@interface MoteSaveContinuation : NSObject
@property(nonatomic) NSInteger action;
@property(nonatomic, copy, nullable) NSString *path;
@property(nonatomic, copy, nullable) NSString *text;
- (void)reset;
@end

NS_ASSUME_NONNULL_END
