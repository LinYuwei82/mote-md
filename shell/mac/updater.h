#pragma once

#import <Cocoa/Cocoa.h>

#if defined(MOTE_FENESTRA_UPDATER)
#include "mote/update_engine.h"
#endif

// 在线更新的「自研检查」入口：拉取 OSS 上的 manifest.json（v2 统一清单）→
// 验签 + 用 core/update 判定 → 自定义弹窗。旧 Mote 壳由 Sparkle 完成下载、
// appcast 验签、替换与重启；MoteFenestra 不链接 Sparkle，使用 manifest v2
// 的 zip 产物，经 SHA256 校验与 Fenestra ApplyStrategy 交换 .app 后重启。
// 检查时机：启动后延迟一次、每 24 小时一次、菜单「检查更新…」立即检查。
@interface MoteUpdater : NSObject

+ (instancetype)sharedUpdater;

// 启动定时检查（幂等）
- (void)start;

// 菜单入口：强制立即检查，并明确告知结果
- (void)checkForUpdatesFromMenu:(id)sender;

#if defined(MOTE_FENESTRA_UPDATER)
// 关于页只读快照：最近一次检查结论（不触发检查）。
- (mote::UpdateCheckSnapshot)fenestraUpdateSnapshot;

// 每次检查结束（含用户关闭结果提示）后回调；供关于页动作触发刷新。
- (void)setFenestraCheckCompletionHandler:(void (^)(void))handler;
#endif

@end
