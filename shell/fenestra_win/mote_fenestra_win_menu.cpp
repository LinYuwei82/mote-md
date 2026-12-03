#include "mote_fenestra_win_menu.h"

#include "fns/kernel/menu.h"
#include "win_encoding/encoding.h"

#include <filesystem>
#include <string>
#include <utility>

namespace mote::fwin {
namespace {

using win_encoding::utf8_to_wide;
using win_encoding::wide_to_utf8;

struct ParsedShortcut {
    BYTE modifiers = 0;
    UINT key = 0;
};

bool key_from_token(const std::string &token, UINT *key)
{
    if (token.size() == 1) {
        const char ch = token[0];
        if (ch >= 'a' && ch <= 'z') {
            *key = static_cast<UINT>(ch - 'a' + 'A');
            return true;
        }
        if (ch >= '0' && ch <= '9') {
            *key = static_cast<UINT>(ch);
            return true;
        }
        if (ch == '/') {
            *key = VK_OEM_2;
            return true;
        }
        return false;
    }
    if (token == "equal") {
        *key = VK_OEM_PLUS;
        return true;
    }
    if (token == "plus") {
        *key = VK_ADD;
        return true;
    }
    if (token == "minus") {
        *key = VK_OEM_MINUS;
        return true;
    }
    if (token == "slash") {
        *key = VK_OEM_2;
        return true;
    }
    return false;
}

std::wstring key_display(const std::string &token)
{
    if (token == "equal")
        return L"=";
    if (token == "plus")
        return L"+";
    if (token == "minus")
        return L"-";
    if (token == "slash")
        return L"/";
    std::wstring wide(token.begin(), token.end());
    for (wchar_t &ch : wide) {
        if (ch >= L'a' && ch <= L'z')
            ch = static_cast<wchar_t>(ch - L'a' + L'A');
    }
    return wide;
}

bool parse_shortcut(const std::string &text, ParsedShortcut *parsed)
{
    ParsedShortcut result;
    bool has_key = false;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t plus = text.find('+', start);
        const std::string token = text.substr(
            start, plus == std::string::npos ? std::string::npos : plus - start);
        if (!token.empty()) {
            if (token == "cmd" || token == "ctrl" || token == "control") {
                result.modifiers |= FCONTROL;
            } else if (token == "option" || token == "alt") {
                result.modifiers |= FALT;
            } else if (token == "shift") {
                result.modifiers |= FSHIFT;
            } else if (key_from_token(token, &result.key)) {
                has_key = true;
            } else {
                return false;
            }
        }
        if (plus == std::string::npos)
            break;
        start = plus + 1;
    }
    if (!has_key)
        return false;
    *parsed = result;
    return true;
}

// 这些编辑命令交给 WebView2 自带通道：源码模式（textarea）和所见即所得
// 的选区/粘贴行为只有 Chromium 原生实现正确。
bool uses_webview_native_edit(mote::CommandId id)
{
    return id == mote::CommandId::Cut || id == mote::CommandId::Copy
        || id == mote::CommandId::Paste || id == mote::CommandId::SelectAll;
}

std::string utf8_of(const wchar_t *text)
{
    return wide_to_utf8(text);
}

std::string menu_escape(const std::string &text)
{
    std::string escaped;
    escaped.reserve(text.size());
    for (const char ch : text) {
        if (ch == '&')
            escaped += "&&";
        else
            escaped += ch;
    }
    return escaped;
}

void append_recent(std::vector<fns::kernel::MenuItem> &out, const std::vector<std::string> &recent)
{
    fns::kernel::MenuItem holder;
    holder.kind = fns::kernel::MenuItemKind::Submenu;
    holder.label = "打开最近(&R)";
    for (size_t i = 0; i < recent.size(); ++i) {
        const std::string &path = recent[i];
        const size_t slash = path.find_last_of("\\/");
        const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
        const std::string parent = slash == std::string::npos ? std::string() : path.substr(0, slash);
        fns::kernel::MenuItem item;
        item.kind = fns::kernel::MenuItemKind::Command;
        item.id = "recent:" + std::to_string(i);
        item.label = menu_escape(name) + "  —  " + menu_escape(parent);
        std::error_code ec;
        item.enabled = std::filesystem::exists(std::filesystem::path(utf8_to_wide(path)), ec);
        holder.children.push_back(std::move(item));
    }
    if (!holder.children.empty())
        holder.children.push_back(fns::kernel::MenuItem{fns::kernel::MenuItemKind::Separator});
    fns::kernel::MenuItem clear;
    clear.kind = fns::kernel::MenuItemKind::Command;
    clear.id = "recent.clear";
    clear.label = "清除记录";
    holder.children.push_back(std::move(clear));
    out.push_back(std::move(holder));
}

std::string menu_title(mote::MenuId id, const std::string &fallback)
{
    switch (id) {
    case mote::MenuId::File: return "文件(&F)";
    case mote::MenuId::Edit: return "编辑(&E)";
    case mote::MenuId::Format: return "格式(&O)";
    case mote::MenuId::View: return "视图(&V)";
    }
    return fallback;
}

} // namespace

std::wstring ShortcutDisplay(const std::string &shortcut)
{
    std::wstring display;
    size_t start = 0;
    while (start <= shortcut.size()) {
        const size_t plus = shortcut.find('+', start);
        const std::string token = shortcut.substr(
            start, plus == std::string::npos ? std::string::npos : plus - start);
        if (!token.empty()) {
            if (!display.empty())
                display += L"+";
            if (token == "cmd" || token == "ctrl" || token == "control")
                display += L"Ctrl";
            else if (token == "option" || token == "alt")
                display += L"Alt";
            else if (token == "shift")
                display += L"Shift";
            else
                display += key_display(token);
        }
        if (plus == std::string::npos)
            break;
        start = plus + 1;
    }
    return display;
}

std::vector<fns::kernel::MenuItem> BuildMenu(const MenuState &state)
{
    using fns::kernel::MenuItem;
    using fns::kernel::MenuItemKind;

    std::vector<MenuItem> bar;
    for (const mote::MenuSpec &spec : mote::menus()) {
        MenuItem holder;
        holder.kind = MenuItemKind::Submenu;
        holder.label = menu_title(spec.id, spec.title);
        for (const mote::CommandId id : spec.items) {
            if (id == mote::CommandId::Separator) {
                MenuItem item;
                item.kind = MenuItemKind::Separator;
                holder.children.push_back(item);
                continue;
            }
            const mote::CommandSpec *command = mote::findCommand(id);
            if (!command)
                continue;
            MenuItem item;
            item.kind = MenuItemKind::Command;
            item.id = std::to_string(static_cast<int>(id));
            item.label = command->title;
            if (!command->shortcuts.empty())
                item.accelerator = utf8_of(ShortcutDisplay(command->shortcuts.front()).c_str());
            item.enabled = true;
            if (command->disabledInSource && state.source)
                item.enabled = false;
            if (state.source
                && (id == mote::CommandId::Cut || id == mote::CommandId::Copy
                    || id == mote::CommandId::Paste))
                item.enabled = false;
            if (command->checkable) {
                if (id == mote::CommandId::ToggleToc)
                    item.checked = state.toc;
                else if (id == mote::CommandId::ToggleSource)
                    item.checked = state.source;
                else if (id == mote::CommandId::ToggleDark)
                    item.checked = state.dark;
                else if (id == mote::CommandId::FollowSystem)
                    item.checked = state.follow_system;
            }
            holder.children.push_back(std::move(item));
        }
        if (spec.id == mote::MenuId::File) {
            holder.children.push_back(MenuItem{MenuItemKind::Separator});
            append_recent(holder.children, state.recent);
            holder.children.push_back(MenuItem{MenuItemKind::Separator});
            MenuItem update;
            update.kind = MenuItemKind::Command;
            update.id = "app.checkUpdate";
            update.label = "检查更新(&U)...";
            holder.children.push_back(std::move(update));
            MenuItem about;
            about.kind = MenuItemKind::Command;
            about.id = "app.about";
            about.label = "关于 Mote(&A)...";
            holder.children.push_back(std::move(about));
            holder.children.push_back(MenuItem{MenuItemKind::Separator});
            MenuItem exit;
            exit.kind = MenuItemKind::Command;
            exit.id = "app.exit";
            exit.label = "退出(&X)";
            exit.accelerator = "Alt+F4";
            holder.children.push_back(std::move(exit));
        }
        bar.push_back(std::move(holder));
    }
    return bar;
}

bool CommandForShortcut(WORD modifiers, UINT key, mote::CommandId *command)
{
    if (!command)
        return false;
    for (const mote::MenuSpec &menu : mote::menus()) {
        for (const mote::CommandId id : menu.items) {
            const mote::CommandSpec *spec = mote::findCommand(id);
            if (!spec || uses_webview_native_edit(id))
                continue;
            for (const std::string &shortcut : spec->shortcuts) {
                ParsedShortcut parsed;
                if (!parse_shortcut(shortcut, &parsed))
                    continue;
                if (parsed.modifiers == modifiers && parsed.key == key) {
                    *command = id;
                    return true;
                }
            }
        }
    }
    return false;
}

} // namespace mote::fwin
