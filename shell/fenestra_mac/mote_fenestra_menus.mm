#import "mote_fenestra_menus.h"

#include "core/command_table.h"

#include "fns/kernel/menu.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

NSString *KeyEquivalentForToken(NSString *token)
{
    if ([token isEqualToString:@"equal"])
        return @"=";
    if ([token isEqualToString:@"plus"])
        return @"+";
    if ([token isEqualToString:@"minus"])
        return @"-";
    if ([token isEqualToString:@"slash"])
        return @"/";
    return token;
}

NSString *KeyFamilyForToken(NSString *token)
{
    if ([token isEqualToString:@"equal"] || [token isEqualToString:@"plus"])
        return @"equal";
    if ([token isEqualToString:@"minus"])
        return @"minus";
    if ([token isEqualToString:@"slash"])
        return @"slash";
    return token;
}

NSString *KeyFamilyForEvent(NSEvent *event)
{
    NSString *chars = [event.charactersIgnoringModifiers lowercaseString];
    if ([chars isEqualToString:@"="] || [chars isEqualToString:@"+"])
        return @"equal";
    if ([chars isEqualToString:@"-"] || [chars isEqualToString:@"_"])
        return @"minus";
    if ([chars isEqualToString:@"/"] || [chars isEqualToString:@"?"])
        return @"slash";
    return chars;
}

NSEventModifierFlags ModifierMaskForToken(NSString *token)
{
    if ([token isEqualToString:@"cmd"])
        return NSEventModifierFlagCommand;
    if ([token isEqualToString:@"ctrl"] || [token isEqualToString:@"control"])
        return NSEventModifierFlagControl;
    if ([token isEqualToString:@"option"] || [token isEqualToString:@"alt"])
        return NSEventModifierFlagOption;
    if ([token isEqualToString:@"shift"])
        return NSEventModifierFlagShift;
    return 0;
}

const NSEventModifierFlags kRelevantFlags = NSEventModifierFlagCommand
    | NSEventModifierFlagControl | NSEventModifierFlagOption | NSEventModifierFlagShift;

BOOL ShortcutToKeyEquivalent(NSString *shortcut, NSString **key, NSEventModifierFlags *flags)
{
    if (shortcut.length == 0)
        return NO;
    NSEventModifierFlags mask = 0;
    NSString *keyToken = nil;
    for (NSString *raw in [shortcut componentsSeparatedByString:@"+"]) {
        NSString *token = [raw lowercaseString];
        const NSEventModifierFlags modifier = ModifierMaskForToken(token);
        if (modifier != 0)
            mask |= modifier;
        else
            keyToken = token;
    }
    if (keyToken.length == 0)
        return NO;
    if (key)
        *key = KeyEquivalentForToken(keyToken);
    if (flags)
        *flags = mask;
    return YES;
}

} // namespace

std::vector<fns::kernel::MenuItem> MoteFenestraBuildMenu()
{
    using fns::kernel::MenuItem;
    using fns::kernel::MenuItemKind;

    std::vector<MenuItem> menu;
    for (const mote::MenuSpec &menuSpec : mote::menus()) {
        MenuItem holder;
        holder.kind = MenuItemKind::Submenu;
        holder.label = menuSpec.title;
        for (const mote::CommandId id : menuSpec.items) {
            if (id == mote::CommandId::Separator) {
                MenuItem item;
                item.kind = MenuItemKind::Separator;
                holder.children.push_back(item);
                continue;
            }
            const mote::CommandSpec *spec = mote::findCommand(id);
            if (!spec)
                continue;
            MenuItem item;
            item.kind = MenuItemKind::Command;
            item.id = std::to_string(static_cast<int>(id));
            item.label = spec->title;
            if (!spec->shortcuts.empty())
                item.accelerator = spec->shortcuts.front();
            item.enabled = true;
            item.checked = false;
            // 剪切/复制/粘贴/全选也走 menu.command：跨块选区需要先问 core，
            // 普通选区再转给 WKWebView 的标准编辑 selector。
            item.standard = fns::kernel::StandardEditCommand::None;
            holder.children.push_back(std::move(item));
        }
        menu.push_back(std::move(holder));
    }
    return menu;
}

namespace {

void ApplyAcceleratorsToMenu(NSMenu *menu,
                             NSMutableDictionary<NSNumber *, NSMenuItem *> *index)
{
    // 勾选/禁用由外壳按 core 状态显式维护，不要让 AppKit 按 target 自动启用。
    menu.autoenablesItems = NO;
    for (NSMenuItem *item in menu.itemArray) {
        if (item.submenu) {
            ApplyAcceleratorsToMenu(item.submenu, index);
            continue;
        }
        id represented = item.representedObject;
        if (![represented isKindOfClass:[NSString class]])
            continue;
        const int tag = [(NSString *)represented intValue];
        if (tag <= 0)
            continue;
        const mote::CommandSpec *spec =
            mote::findCommand(static_cast<mote::CommandId>(tag));
        if (!spec)
            continue;
        if (!spec->shortcuts.empty()) {
            NSString *key = nil;
            NSEventModifierFlags flags = 0;
            NSString *shortcut =
                [NSString stringWithUTF8String:spec->shortcuts.front().c_str()];
            if (ShortcutToKeyEquivalent(shortcut, &key, &flags)) {
                item.keyEquivalent = key;
                item.keyEquivalentModifierMask = flags;
            }
        }
        index[@(tag)] = item;
    }
}

NSMutableDictionary<NSNumber *, NSMenuItem *> *gMenuIndex = nil;

} // namespace

void MoteFenestraApplyAccelerators(NSMenu *mainMenu,
                                   NSMutableDictionary<NSNumber *, NSMenuItem *> *index)
{
    if (!mainMenu || !index)
        return;
    ApplyAcceleratorsToMenu(mainMenu, index);
}

NSMutableDictionary<NSNumber *, NSMenuItem *> *MoteFenestraMenuIndex(void)
{
    if (gMenuIndex == nil)
        gMenuIndex = [NSMutableDictionary dictionary];
    return gMenuIndex;
}

void MoteFenestraDumpMenu(NSMenu *mainMenu)
{
    if (!mainMenu)
        return;
    for (NSMenuItem *top in mainMenu.itemArray) {
        std::fprintf(stderr, "MENU %s\n", top.title.UTF8String ?: "(nil)");
        for (NSMenuItem *item in top.submenu.itemArray) {
            if (item.isSeparatorItem)
                continue;
            std::fprintf(stderr, "MENU   [%s] key=%s mask=%lu state=%ld enabled=%d\n",
                         item.title.UTF8String ?: "",
                         item.keyEquivalent.UTF8String ?: "",
                         (unsigned long)item.keyEquivalentModifierMask,
                         (long)item.state, item.enabled ? 1 : 0);
        }
    }
}

BOOL MoteFenestraEventMatchesShortcut(NSEvent *event, NSString *shortcut)
{
    NSString *key = nil;
    NSEventModifierFlags expected = 0;
    if (!ShortcutToKeyEquivalent(shortcut, &key, &expected))
        return NO;

    const NSEventModifierFlags actual = event.modifierFlags & kRelevantFlags;
    NSString *family = KeyFamilyForToken([key lowercaseString]);
    const bool symbolKey = [family isEqualToString:@"equal"]
        || [family isEqualToString:@"minus"] || [family isEqualToString:@"slash"];
    const NSEventModifierFlags comparableExpected =
        symbolKey ? (expected & ~NSEventModifierFlagShift) : expected;
    const NSEventModifierFlags comparableActual =
        symbolKey ? (actual & ~NSEventModifierFlagShift) : actual;
    if (comparableExpected != comparableActual)
        return NO;
    return [KeyFamilyForEvent(event) isEqualToString:family];
}
