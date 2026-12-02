#pragma once

#include <windows.h>

#include <string>
#include <vector>

#include "core/command_table.h"

namespace fns::kernel {
struct MenuItem;
}

namespace mote::fwin {

// 菜单状态：勾选/禁用与「打开最近」条目都来自当前窗口。
struct MenuState {
    bool toc = false;
    bool source = false;
    bool dark = false;
    bool follow_system = true;
    std::vector<std::string> recent;
};

// 菜单唯一来源仍是 core/command_table；这里只转成 Fenestra 的平台无关 Menu 模型。
std::vector<fns::kernel::MenuItem> BuildMenu(const MenuState &state);

// 快捷键匹配（cmd 在 Windows 上映射为 Ctrl；编辑类命令留给 WebView2 原生通道）。
bool CommandForShortcut(WORD modifiers, UINT key, mote::CommandId *command);

// 菜单展示文案：cmd+shift+s -> Ctrl+Shift+S。
std::wstring ShortcutDisplay(const std::string &shortcut);

} // namespace mote::fwin
