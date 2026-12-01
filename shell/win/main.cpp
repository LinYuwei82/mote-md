#include "main_window.h"
#include "menus.h"

#include "win_encoding/encoding.h"

#include "core/perf.h"

#include <windows.h>

#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <winternl.h>

#include <string>

namespace {

std::string wide_to_utf8(const wchar_t *text)
{
    if (!text)
        return std::string();
    return win_encoding::wide_to_utf8(text);
}

// ---- .md 默认程序引导 ----
// 安装器只注册 ProgID + OpenWithProgids，不碰 UserChoice。默认程序只能由用户
// 在系统设置里自己选，所以首次启动（或 .md 仍未指向本程序时）提示一次并打开
// 「默认应用」页；提示过就写一次性标记，之后不再打扰。
constexpr wchar_t kGuideMarkerKey[] = L"Software\\Mote";
constexpr wchar_t kGuideMarkerValue[] = L"MdAssociationGuideShown";
constexpr DWORD kPathBufferSize = 1024;

bool md_opens_with_mote()
{
    wchar_t target[kPathBufferSize] = {};
    DWORD size = static_cast<DWORD>(sizeof(target));
    if (AssocQueryStringW(ASSOCF_NOTRUNCATE, ASSOCSTR_EXECUTABLE, L".md", nullptr,
                          target, &size) != S_OK)
        return false;
    std::wstring exe(target);
    if (exe.size() >= 2 && exe.front() == L'"' && exe.back() == L'"')
        exe = exe.substr(1, exe.size() - 2);

    wchar_t self[kPathBufferSize] = {};
    const DWORD self_size = GetModuleFileNameW(nullptr, self, kPathBufferSize);
    if (self_size == 0 || self_size >= kPathBufferSize)
        return false;
    return lstrcmpiW(exe.c_str(), self) == 0;
}

bool association_guide_shown()
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kGuideMarkerKey, 0, KEY_QUERY_VALUE, &key)
        != ERROR_SUCCESS)
        return false;
    DWORD value = 0;
    DWORD size = sizeof(value);
    const bool shown =
        RegQueryValueExW(key, kGuideMarkerValue, nullptr, nullptr,
                         reinterpret_cast<BYTE *>(&value), &size) == ERROR_SUCCESS
        && value != 0;
    RegCloseKey(key);
    return shown;
}

void mark_association_guide_shown()
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kGuideMarkerKey, 0, nullptr, 0, KEY_SET_VALUE,
                        nullptr, &key, nullptr) != ERROR_SUCCESS)
        return;
    const DWORD value = 1;
    RegSetValueExW(key, kGuideMarkerValue, 0, REG_DWORD,
                   reinterpret_cast<const BYTE *>(&value), sizeof(value));
    RegCloseKey(key);
}

bool running_on_windows_11()
{
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll)
        return false;
    using RtlGetVersionFn = LONG(WINAPI *)(PRTL_OSVERSIONINFOW);
    const auto fn = reinterpret_cast<RtlGetVersionFn>(
        GetProcAddress(ntdll, "RtlGetVersion"));
    RTL_OSVERSIONINFOW info = {};
    info.dwOSVersionInfoSize = sizeof(info);
    return fn && fn(&info) == 0 && info.dwBuildNumber >= 22000;
}

void open_default_apps_settings()
{
    HINSTANCE result = nullptr;
    if (running_on_windows_11()) {
        result = ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps", nullptr,
                               nullptr, SW_SHOWNORMAL);
    } else {
        // Win10 的经典默认程序页；打不开时回退到 Settings URI
        result = ShellExecuteW(nullptr, L"open", L"control.exe",
                               L"/name Microsoft.DefaultPrograms", nullptr,
                               SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) <= 32)
            result = ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps",
                                   nullptr, nullptr, SW_SHOWNORMAL);
    }
}

void maybe_show_association_guide(HWND owner)
{
    if (association_guide_shown())
        return;
    // 先写标记再提示，避免用户没点就再次启动时重复弹出
    mark_association_guide_shown();
    if (md_opens_with_mote())
        return;

    MessageBoxW(owner,
                L"Mote 不会自动修改你的默认程序。\n\n"
                L"如果希望双击 .md 文件直接用 Mote 打开，请在接下来打开的"
                L"「默认应用」设置里，把 .md 的默认程序选为 Mote。\n\n"
                L"此提示只显示这一次。",
                L"Mote 文件关联", MB_OK | MB_ICONINFORMATION);
    open_default_apps_settings();
}

// 应用级消息循环（多窗口共享）：加速键按当前活动窗口翻译；
// 末窗 WM_DESTROY 发 PostQuitMessage 后自然退出。
int run_message_loop()
{
    HACCEL accel = mote::win::build_accelerators();
    MSG message = {};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        HWND active = GetActiveWindow();
        if (accel && active && TranslateAcceleratorW(active, accel, &message))
            continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (accel)
        DestroyAcceleratorTable(accel);
    return static_cast<int>(message.wParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_command)
{
    mote::perfReset();
    mote::perfMark("win:proc_entry");
    // 先声明 DPI 感知，再建窗口：WebView2 的 bounds 才能按物理像素对齐
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com))
        return 1;

    INITCOMMONCONTROLSEX controls = {};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&controls);

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    // 单实例转发：应用已在运行时双击 .md，把路径交给已有实例（由它开新窗口）
    // 并退出，不再冷启动第二个进程（配合免重载，热打开接近秒开）。
    if (argc > 1 && argv && argv[1]) {
        const std::string forwarded = wide_to_utf8(argv[1]);
        if (MoteMainWindow::forward_path_to_existing(forwarded)) {
            LocalFree(argv);
            if (SUCCEEDED(com))
                CoUninitialize();
            return 0;
        }
    }

    int exit_code = 1;
    {
        // 首窗口即带命令行文件（保持免双载优化）；后续窗口由转发/菜单创建
        const std::string pending = argc > 1 && argv && argv[1]
            ? wide_to_utf8(argv[1])
            : std::string();
        if (MoteMainWindow::create_new(instance, pending, show_command)) {
            mote::perfMark("win:window_shown");
            maybe_show_association_guide(GetActiveWindow());
            exit_code = run_message_loop();
        }
    }

    if (argv)
        LocalFree(argv);
    CoUninitialize();
    return exit_code;
}
