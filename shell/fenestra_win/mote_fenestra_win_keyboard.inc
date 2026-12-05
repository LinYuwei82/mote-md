namespace {

LRESULT CALLBACK ShellSubclassProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
                                   UINT_PTR, DWORD_PTR ref_data)
{
    auto *shell = reinterpret_cast<Shell *>(ref_data);
    switch (message) {
    case WM_CLOSE:
        if (shell)
            shell->requestClose();
        return 0;
    case WM_SIZE:
        if (shell)
            shell->resizeContent();
        return 0;
    case WM_TIMER:
        if (wparam == mote::win::kUpdateTimer) {
            mote::win::run_update_timer(hwnd);
            return 0;
        }
        if (shell
            && (wparam == kStartupCommandTimer || wparam == kDropProbeTimer
                || wparam == kEvalTimer || wparam == kOpen2Timer)) {
            shell->handleTimer(static_cast<UINT_PTR>(wparam));
            return 0;
        }
        break;
    case mote::win::kUpdateResultMessage:
        mote::win::handle_update_message(hwnd, lparam);
        return 0;
    case kShortcutMessage:
        if (shell)
            shell->performCommand(static_cast<mote::CommandId>(wparam));
        return 0;
    case WM_SETTINGCHANGE:
        if (shell)
            shell->handleSettingChange(wparam, lparam);
        break;
    case WM_ACTIVATE:
        if (LOWORD(wparam) != WA_INACTIVE && shell)
            shell->activate();
        break;
    case WM_GETMINMAXINFO: {
        const UINT dpi = GetDpiForWindow(hwnd);
        auto *info = reinterpret_cast<MINMAXINFO *>(lparam);
        info->ptMinTrackSize.x = MulDiv(kMinWidth, dpi, 96);
        info->ptMinTrackSize.y = MulDiv(kMinHeight, dpi, 96);
        return 0;
    }
    default:
        break;
    }
    return DefSubclassProc(hwnd, message, wparam, lparam);
}

HHOOK g_keyboard_hook = nullptr;
bool g_hook_ctrl = false;
bool g_hook_shift = false;
bool g_hook_alt = false;
UINT g_last_shortcut_key = 0;
ULONGLONG g_last_shortcut_tick = 0;

LRESULT CALLBACK KeyboardHookProc(int code, WPARAM wparam, LPARAM lparam)
{
    if (code != HC_ACTION)
        return CallNextHookEx(nullptr, code, wparam, lparam);

    const UINT key = reinterpret_cast<KBDLLHOOKSTRUCT *>(lparam)->vkCode;
    const bool down = wparam == WM_KEYDOWN || wparam == WM_SYSKEYDOWN;
    const bool up = wparam == WM_KEYUP || wparam == WM_SYSKEYUP;

    switch (key) {
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
        g_hook_ctrl = down;
        break;
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
        g_hook_shift = down;
        break;
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
        g_hook_alt = down;
        break;
    default:
        break;
    }

    if (up) {
        g_last_shortcut_key = 0;
        return CallNextHookEx(nullptr, code, wparam, lparam);
    }
    if (!down)
        return CallNextHookEx(nullptr, code, wparam, lparam);

    const HWND foreground = GetForegroundWindow();
    const HWND root = foreground ? GetAncestor(foreground, GA_ROOT) : nullptr;
    if (!root)
        return CallNextHookEx(nullptr, code, wparam, lparam);
    wchar_t cls[64] = {};
    GetClassNameW(root, cls, 64);
    if (wcscmp(cls, kFenestraWindowClass) != 0) {
        if (!env_string("MOTE_KEYLOG").empty() && down) {
            wchar_t title[256] = {};
            GetWindowTextW(root, title, 256);
            LogLine("NATIVE key elsewhere vk=" + std::to_string(key) + " class="
                    + wide_to_utf8(cls) + " title=" + wide_to_utf8(title));
        }
        return CallNextHookEx(nullptr, code, wparam, lparam);
    }
    Shell *shell = g_app ? g_app->shellForWindow(root) : nullptr;
    if (!shell)
        return CallNextHookEx(nullptr, code, wparam, lparam);

    if (key == g_last_shortcut_key && GetTickCount64() - g_last_shortcut_tick < 400)
        return 1;

    WORD modifiers = 0;
    if (g_hook_ctrl || (GetAsyncKeyState(VK_CONTROL) & 0x8000))
        modifiers |= FCONTROL;
    if (g_hook_shift || (GetAsyncKeyState(VK_SHIFT) & 0x8000))
        modifiers |= FSHIFT;
    if (g_hook_alt || (GetAsyncKeyState(VK_MENU) & 0x8000))
        modifiers |= FALT;

    if (!env_string("MOTE_KEYLOG").empty())
        LogLine("NATIVE keydown vk=" + std::to_string(key)
                + " mods=" + std::to_string(modifiers));

    // Ctrl+V 先问剪贴板是不是图片：Chromium 转码会丢 alpha。
    if (key == 'V' && modifiers == FCONTROL) {
        if (shell->pasteClipboardImageShortcut()) {
            g_last_shortcut_key = key;
            g_last_shortcut_tick = GetTickCount64();
            return 1;
        }
    }

    mote::CommandId command = mote::CommandId::New;
    if (!CommandForShortcut(modifiers, key, &command))
        return CallNextHookEx(nullptr, code, wparam, lparam);

    g_last_shortcut_key = key;
    g_last_shortcut_tick = GetTickCount64();
    if (!env_string("MOTE_KEYLOG").empty())
        LogLine("NATIVE key vk=" + std::to_string(key)
                + " mods=" + std::to_string(modifiers));
    PostMessageW(root, kShortcutMessage, static_cast<WPARAM>(command), 0);
    return 1;
}

} // namespace

void InstallKeyboardHook()
{
    if (g_keyboard_hook)
        return;
    g_hook_ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    g_hook_shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    g_hook_alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    g_keyboard_hook = SetWindowsHookExW(WH_KEYBOARD_LL, &KeyboardHookProc,
                                        GetModuleHandleW(nullptr), 0);
    LogLine(std::string("NATIVE keyboard hook ") + (g_keyboard_hook ? "on" : "failed"));
}

void RemoveKeyboardHook()
{
    if (g_keyboard_hook) {
        UnhookWindowsHookEx(g_keyboard_hook);
        g_keyboard_hook = nullptr;
    }
}
