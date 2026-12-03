#pragma once

#import <Cocoa/Cocoa.h>

#include <string>
#include <vector>

namespace fns::kernel {
struct MenuItem;
}

// 菜单唯一来源仍是 core/command_table：这里只把 MenuSpec 转成 Fenestra 的
// 平台无关 Menu 模型，再对 Fenestra 生成的 NSMenu 补 keyEquivalent。
// （Fenestra 的 MenuItem.accelerator 目前只作文案，Cocoa 后端不注册快捷键。）
std::vector<fns::kernel::MenuItem> MoteFenestraBuildMenu();

// 递归给 NSMenu 项补快捷键，并按 CommandId 建索引（供勾选/禁用同步）。
void MoteFenestraApplyAccelerators(NSMenu *mainMenu,
                                   NSMutableDictionary<NSNumber *, NSMenuItem *> *index);

// 快捷键匹配（沿用旧壳的字符族口径：= / +、- / _、/ / ? 视为同一键）。
BOOL MoteFenestraEventMatchesShortcut(NSEvent *event, NSString *shortcut);

// 全局菜单项索引：应用菜单构建一次，各窗口按自身状态同步勾选。
NSMutableDictionary<NSNumber *, NSMenuItem *> *MoteFenestraMenuIndex(void);

// 诊断：打印最终 NSMenu 的标题与 keyEquivalent（MOTE_KEYLOG=1 时调用）。
void MoteFenestraDumpMenu(NSMenu *mainMenu);
