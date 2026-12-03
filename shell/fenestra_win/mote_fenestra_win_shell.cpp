#include "mote_fenestra_win_shell.h"

#include "mote_fenestra_win_menu.h"
#include "mote_fenestra_win_page.h"

#include "about_dialog.h"
#include "dialogs.h"
#include "env.h"
#include "html_export.h"
#include "pdf_export.h"
#include "updater_win.h"
#include "win_encoding/encoding.h"

#include "core/editor_controller.h"
#include "core/inject_chunks.h"
#include "core/js_bridge.h"
#include "core/json.h"
#include "core/paths.h"
#include "core/perf.h"
#include "core/recent_files.h"
#include "core/text_encoding.h"

#include "fns/kernel/event.h"
#include "fns/kernel/menu.h"
#include "fns/kernel/runtime.h"
#include "fns/kernel/status.h"
#include "fns/kernel/webview.h"
#include "fns/kernel/window.h"

#include "mote/update_engine.h"

#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mote::fwin {
namespace {

using win_encoding::utf8_to_wide;
using win_encoding::wide_to_utf8;

constexpr wchar_t kFenestraWindowClass[] = L"FenestraWindow";
constexpr int kDefaultWidth = 1180;
constexpr int kDefaultHeight = 820;
constexpr int kMinWidth = 760;
constexpr int kMinHeight = 520;
constexpr std::size_t kScriptBudget = 512 * 1024;
constexpr std::size_t kMessageBudget = 1536 * 1024;

constexpr UINT_PTR kStartupCommandTimer = 1;
constexpr UINT_PTR kDropProbeTimer = 3;
constexpr UINT_PTR kEvalTimer = 5;
constexpr UINT_PTR kOpen2Timer = 6;

App *g_app = nullptr;

void LogLine(const std::string &text)
{
    const std::wstring wide = utf8_to_wide(text);
    OutputDebugStringW(wide.c_str());
    OutputDebugStringW(L"\n");
    const std::string path = env_value("MOTE_LOG");
    if (!path.empty()) {
        std::ofstream file(std::filesystem::path(utf8_to_wide(path)),
                           std::ios::app | std::ios::binary);
        if (file)
            file << text << "\n";
    }
}

std::string parent_dir(const std::string &path)
{
    const size_t slash = path.find_last_of("\\/");
    if (slash == std::string::npos)
        return std::string();
    if (slash == 0)
        return path.substr(0, 1);
    return path.substr(0, slash);
}

std::string file_name(const std::string &path)
{
    const size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string documents_dir()
{
    PWSTR raw = nullptr;
    std::string result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &raw)) && raw)
        result = wide_to_utf8(raw);
    if (raw)
        CoTaskMemFree(raw);
    if (result.empty()) {
        wchar_t current[MAX_PATH] = {};
        GetCurrentDirectoryW(MAX_PATH, current);
        result = wide_to_utf8(current);
    }
    return result;
}

bool read_text_file(const std::string &path, std::string *text)
{
    std::ifstream file(std::filesystem::path(utf8_to_wide(path)), std::ios::binary);
    if (!file)
        return false;
    text->assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    *text = mote::normalizeTextEncoding(*text);
    *text = win_encoding::decode_strict_utf8_or_acp(*text);
    return true;
}

bool write_text_file(const std::string &path, const std::string &text)
{
    const std::filesystem::path target(utf8_to_wide(path));
    std::filesystem::path temp = target;
    temp += L".tmp-" + std::to_wstring(GetCurrentProcessId());
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file)
            return false;
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.flush();
        if (!file.good()) {
            file.close();
            std::error_code ignored;
            std::filesystem::remove(temp, ignored);
            return false;
        }
    }

    if (!ReplaceFileW(target.c_str(), temp.c_str(), nullptr,
                      REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr)) {
        const DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND) {
            std::error_code ignored;
            std::filesystem::remove(temp, ignored);
            return false;
        }
        if (!MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            std::error_code ignored;
            std::filesystem::remove(temp, ignored);
            return false;
        }
    }
    return true;
}

std::string with_extension(std::string path, const char *extension)
{
    const size_t slash = path.find_last_of("\\/");
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
        path += std::string(".") + extension;
    return path;
}

int hex_value(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

std::string url_to_local_path(const std::string &text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            const int hi = hex_value(text[i + 1]);
            const int lo = hex_value(text[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>(hi * 16 + lo));
                i += 2;
                continue;
            }
        }
        out.push_back(text[i] == '/' ? '\\' : text[i]);
    }
    return out;
}

std::string canonical_path(const std::string &path)
{
    try {
        std::filesystem::path p(utf8_to_wide(path));
        std::error_code ec;
        std::filesystem::path resolved = std::filesystem::weakly_canonical(p, ec);
        if (!ec)
            return wide_to_utf8(resolved.wstring());
        return wide_to_utf8(std::filesystem::absolute(p).wstring());
    } catch (...) {
        return path;
    }
}

bool same_path(const std::string &a, const std::string &b)
{
    if (a.empty() || b.empty())
        return false;
    std::string left = canonical_path(a);
    std::string right = canonical_path(b);
    for (char &c : left) {
        if (c == '/')
            c = '\\';
        else if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c + ('a' - 'A'));
    }
    for (char &c : right) {
        if (c == '/')
            c = '\\';
        else if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c + ('a' - 'A'));
    }
    return left == right;
}

// 剪贴板里的 CF_DIB 是裸 BITMAPINFOHEADER + 像素；补文件头后用 WIC 解码，
// 32bpp 且带真实 alpha 时按 BGRA 原样送 PNG 编码器，避免截图粘贴丢透明。
bool encode_dib_to_png(const std::vector<std::uint8_t> &dib, std::vector<std::uint8_t> *png)
{
    if (dib.size() < sizeof(BITMAPINFOHEADER))
        return false;

    BITMAPINFOHEADER info = {};
    std::memcpy(&info, dib.data(), sizeof(info));

    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))))
        return false;

    ComPtr<IWICBitmapSource> source;
    if (info.biBitCount == 32 && info.biCompression == BI_RGB && info.biWidth > 0
        && info.biHeight != 0) {
        const size_t width = static_cast<size_t>(info.biWidth);
        const size_t height = static_cast<size_t>(info.biHeight < 0 ? -info.biHeight
                                                                     : info.biHeight);
        const size_t stride = width * 4;
        const size_t offset = static_cast<size_t>(info.biSize);
        if (offset >= sizeof(BITMAPINFOHEADER) && dib.size() >= offset + stride * height) {
            const std::uint8_t *raw = dib.data() + offset;
            bool any_alpha = false;
            bool any_translucent = false;
            for (size_t pixel = 0; pixel < width * height; ++pixel) {
                const std::uint8_t alpha = raw[pixel * 4 + 3];
                any_alpha = any_alpha || alpha != 0;
                any_translucent = any_translucent || alpha != 255;
            }
            if (any_alpha && any_translucent) {
                std::vector<std::uint8_t> pixels(stride * height);
                const bool top_down = info.biHeight < 0;
                for (size_t row = 0; row < height; ++row) {
                    const size_t source_row = top_down ? row : height - 1 - row;
                    std::memcpy(pixels.data() + row * stride, raw + source_row * stride,
                                stride);
                }
                ComPtr<IWICBitmap> bitmap;
                if (SUCCEEDED(factory->CreateBitmapFromMemory(
                        static_cast<UINT>(width), static_cast<UINT>(height),
                        GUID_WICPixelFormat32bppBGRA, static_cast<UINT>(stride),
                        static_cast<UINT>(pixels.size()), pixels.data(), &bitmap)))
                    source = bitmap;
            }
        }
    }

    if (!source) {
        BITMAPFILEHEADER file = {};
        file.bfType = 0x4D42;
        file.bfOffBits = static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + info.biSize);
        if (info.biBitCount <= 8) {
            const DWORD colors = info.biClrUsed ? info.biClrUsed : (1u << info.biBitCount);
            file.bfOffBits += colors * 4;
        } else if (info.biCompression == BI_BITFIELDS) {
            file.bfOffBits += 12;
        }
        file.bfSize = static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + dib.size());

        std::vector<std::uint8_t> bmp(file.bfSize);
        std::memcpy(bmp.data(), &file, sizeof(file));
        std::memcpy(bmp.data() + sizeof(file), dib.data(), dib.size());

        ComPtr<IStream> input;
        input.Attach(SHCreateMemStream(bmp.data(), static_cast<UINT>(bmp.size())));
        if (!input)
            return false;

        ComPtr<IWICBitmapDecoder> decoder;
        if (FAILED(factory->CreateDecoderFromStream(input.Get(), nullptr,
                                                    WICDecodeMetadataCacheOnLoad,
                                                    &decoder)))
            return false;
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(0, &frame)))
            return false;
        source = frame;
    }

    ComPtr<IStream> output;
    output.Attach(SHCreateMemStream(nullptr, 0));
    if (!output)
        return false;
    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)))
        return false;
    if (FAILED(encoder->Initialize(output.Get(), WICBitmapEncoderNoCache)))
        return false;

    ComPtr<IWICBitmapFrameEncode> encode_frame;
    ComPtr<IPropertyBag2> properties;
    if (FAILED(encoder->CreateNewFrame(&encode_frame, &properties)))
        return false;
    if (FAILED(encode_frame->Initialize(properties.Get())))
        return false;
    if (FAILED(encode_frame->WriteSource(source.Get(), nullptr)))
        return false;
    if (FAILED(encode_frame->Commit()) || FAILED(encoder->Commit()))
        return false;

    STATSTG stat = {};
    if (FAILED(output->Stat(&stat, STATFLAG_NONAME)))
        return false;
    LARGE_INTEGER start = {};
    output->Seek(start, STREAM_SEEK_SET, nullptr);
    png->assign(static_cast<size_t>(stat.cbSize.QuadPart), 0);
    ULONG read = 0;
    if (FAILED(output->Read(png->data(), static_cast<ULONG>(png->size()), &read)))
        return false;
    png->resize(read);
    return !png->empty();
}

bool clipboard_has_image()
{
    if (!IsClipboardFormatAvailable(CF_DIB))
        return IsClipboardFormatAvailable(RegisterClipboardFormatW(L"PNG")) != FALSE;
    return true;
}

class RegStore final : public mote::SettingsStore
{
public:
    std::string getString(const std::string &key) override
    {
        HKEY hkey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Mote", 0, KEY_QUERY_VALUE, &hkey)
            != ERROR_SUCCESS)
            return std::string();
        wchar_t buffer[8192] = {};
        DWORD size = sizeof(buffer);
        DWORD type = 0;
        const bool ok = RegQueryValueExW(hkey, utf8_to_wide(key).c_str(), nullptr, &type,
                                         reinterpret_cast<LPBYTE>(buffer), &size)
                == ERROR_SUCCESS
            && type == REG_SZ;
        RegCloseKey(hkey);
        return ok ? wide_to_utf8(buffer) : std::string();
    }
    void setString(const std::string &key, const std::string &value) override
    {
        HKEY hkey = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Mote", 0, nullptr, 0, KEY_SET_VALUE,
                            nullptr, &hkey, nullptr)
            != ERROR_SUCCESS)
            return;
        const std::wstring wide = utf8_to_wide(value);
        const DWORD bytes = static_cast<DWORD>((wide.size() + 1) * sizeof(wchar_t));
        RegSetValueExW(hkey, utf8_to_wide(key).c_str(), 0, REG_SZ,
                       reinterpret_cast<const BYTE *>(wide.c_str()), bytes);
        RegCloseKey(hkey);
    }
    void clearString(const std::string &key) override
    {
        HKEY hkey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Mote", 0, KEY_SET_VALUE, &hkey)
            == ERROR_SUCCESS) {
            RegDeleteValueW(hkey, utf8_to_wide(key).c_str());
            RegCloseKey(hkey);
        }
    }
    std::string newInstallId() override { return std::string(); }
};

mote::RecentFiles &recent_files()
{
    static RegStore store;
    static mote::RecentFiles recent(store);
    return recent;
}

std::string env_string(const char *name)
{
    return env_value(name);
}

LRESULT CALLBACK ShellSubclassProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
                                   UINT_PTR subclass_id, DWORD_PTR ref_data);

} // namespace

// EditorHost → Fenestra Runtime 的适配层。只做转发，文档状态机与消息语义留在 core。
class Host final : public mote::EditorHost
{
public:
    Host(Shell &owner, fns::kernel::Runtime *runtime) : owner_(owner), runtime_(runtime) {}

    void evaluateJs(const std::string &script) override { owner_.evaluate(script); }
    void loadPage(const std::string &base_dir) override { owner_.loadPageInternal(base_dir); }
    void injectDocument(const std::string &text) override { owner_.injectMarkdown(text); }
    void setClipboard(const std::string &text, const std::string &html) override
    {
        if (!html.empty()) {
            runtime_->set_clipboard_html(html, text);
            return;
        }
        runtime_->set_clipboard_text(text);
    }
    std::string clipboardText() override
    {
        const auto text = runtime_->clipboard_text();
        return text ? *text : std::string();
    }
    bool clipboardImage(std::vector<std::uint8_t> *bytes, std::string *mime) override
    {
        return owner_.clipboardImage(bytes, mime);
    }
    void openExternal(const std::string &url) override { owner_.openExternal(url); }
    void saveRequested(const std::string &text) override { owner_.saveText(text); }
    void openRequested() override { owner_.openDocument(); }
    void dropReceived(const std::string &name, const std::string &text) override
    {
        owner_.dropReceived(name, text);
    }
    void exportHtmlReady(const std::string &html) override { owner_.exportHtmlReady(html); }
    void exportPdfRequested(const std::string &path) override
    {
        owner_.exportPdfRequested(path);
    }
    void exportPdfFailed(const std::string &message) override { owner_.showStatus(message); }
    void fileDropRequested(const std::string &path) override
    {
        owner_.fileDropRequested(path);
    }
    void statusMessage(const std::string &message) override { owner_.showStatus(message); }
    void errorOccurred(const std::string &message) override
    {
        owner_.showStatus("前端错误：" + message);
    }
    void ready() override { owner_.pageBecameReady(); }
    void dirtyChanged(bool dirty) override
    {
        LogLine(std::string("NATIVE dirty=") + (dirty ? "1" : "0"));
        owner_.updateTitle();
    }
    void viewStateChanged(const mote::ViewState &state) override
    {
        owner_.applyViewState(state);
    }
    void statsChanged(int cjk, int words) override
    {
        if (!env_string("MOTE_KEYLOG").empty())
            LogLine("NATIVE stats cjk=" + std::to_string(cjk)
                    + " words=" + std::to_string(words));
    }
    void logMessage(const std::string &message) override
    {
        if (!env_string("MOTE_KEYLOG").empty() || !env_string("MOTE_EVAL").empty()
            || mote::perfEnabled())
            LogLine("JSLOG " + message);
    }

private:
    Shell &owner_;
    fns::kernel::Runtime *runtime_;
};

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

Shell::Shell(App &app, std::size_t index, HWND hwnd, const std::string &pending_path)
    : app_(app)
    , index_(index)
    , hwnd_(hwnd)
{
    runtime_ = &app_.runtime();
    window_ = runtime_->window_at(index_);
    webview_ = runtime_->webview_at(index_);

    host_ = std::make_unique<Host>(*this, runtime_);
    controller_ = std::make_unique<mote::EditorController>(*host_);
    const std::string profile = env_string("USERPROFILE");
    if (!profile.empty())
        controller_->setReadAccessRoot(profile);

    if (webview_) {
        webview_->on_message([this](std::string_view text) { onRawMessage(text); });
    }
    SetWindowSubclass(hwnd_, &ShellSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));

    dark_mode_ = systemIsDark();
    applyTheme();
    updateTitle();

    if (!pending_path.empty())
        openPath(pending_path);
    else
        startBlank();
}

Shell::~Shell()
{
    if (webview_) {
        webview_->set_file_drop_handler({});
        webview_->on_message({});
    }
    controller_.reset();
    host_.reset();
    if (hwnd_ && IsWindow(hwnd_))
        RemoveWindowSubclass(hwnd_, &ShellSubclassProc, 1);
}

void Shell::show()
{
    if (!window_)
        return;
    window_->show();
    window_->focus();
    visible_ = true;
    activate();
}

void Shell::activate()
{
    // Fenestra 的单实例转发/外部激活可能直接 ShowWindow，不经过 Shell::show()；
    // WM_ACTIVATE 里把可见状态补回来，避免多窗口计数仍是隐藏。
    visible_ = true;
    app_.setActive(this);
    rebuildMenu();
}

void Shell::hideWindow()
{
    if (window_)
        window_->hide();
    visible_ = false;
    app_.onShellHidden(this);
}

bool Shell::dirty() const
{
    return controller_ && controller_->dirty();
}

std::string Shell::displayName() const
{
    return file_path_.empty() ? std::string("未命名") : file_name(file_path_);
}

void Shell::updateTitle()
{
    if (!window_)
        return;
    std::string title = displayName();
    if (dirty())
        title += "*";
    title += " - Mote";
    window_->set_title(title);
}

void Shell::evaluate(const std::string &script)
{
    if (webview_)
        webview_->eval(script);
}

void Shell::loadPageInternal(const std::string &base_dir)
{
    if (!webview_)
        return;
    const unsigned long long generation =
        controller_ ? controller_->pageGeneration() : 0;
    const bool blank = blank_load_;
    blank_load_ = false;
    // 开发态：MOTE_DEV_URL 指向 Vite dev server；生产（未设置）仍走 WritePage。
    const std::wstring dev_url = DevPageUrl(base_dir, generation, blank);
    if (!dev_url.empty()) {
        mote::perfMark("fenestra_win:navigate");
        LogLine("NATIVE navigate dev gen=" + std::to_string(generation)
                + " blank=" + (blank ? "1" : "0") + " dir=" + base_dir
                + " url=" + wide_to_utf8(dev_url));
        if (!webview_->load_url(wide_to_utf8(dev_url)))
            LogLine("NATIVE load_url failed");
        return;
    }
    const std::wstring url = WritePage(base_dir, generation, blank, static_cast<int>(index_));
    if (url.empty()) {
        showStatus("页面生成失败：请确认发布包内的 web 目录完整");
        return;
    }
    mote::perfMark("fenestra_win:navigate");
    LogLine("NATIVE navigate gen=" + std::to_string(generation)
            + " blank=" + (blank ? "1" : "0") + " dir=" + base_dir);
    if (!webview_->load_url(wide_to_utf8(url)))
        LogLine("NATIVE load_url failed");
}

void Shell::injectMarkdown(const std::string &text)
{
    if (!webview_) {
        // core 在 ready 前会缓存正文，等 ready 后重走这里。
        return;
    }
    const std::string quoted = mote::quoteJson(text);
    if (quoted.size() <= kScriptBudget) {
        mote::perfMark("fenestra_win:inject_script");
        webview_->eval(mote::js::setMarkdown(text));
        return;
    }

    const std::string payload = "{\"__mote\":\"setMarkdown\",\"text\":" + quoted + "}";
    if (payload.size() <= kMessageBudget) {
        mote::perfMark("fenestra_win:inject_message");
        webview_->post_text(payload);
        return;
    }

    mote::perfMark("fenestra_win:inject_chunks");
    webview_->eval("window.__moteInject=[];");
    for (const std::string &chunk : mote::splitUtf8ByBudget(text, kScriptBudget))
        webview_->eval("window.__moteInject.push(" + mote::quoteJson(chunk) + ");");
    webview_->eval("(function(){var t=(window.__moteInject||[]).join('');"
                   "window.__moteInject=[];window.mote&&window.mote.setMarkdown(t);})();");
}

void Shell::onRawMessage(std::string_view text)
{
    constexpr std::string_view prefix = "mote:";
    if (!text.starts_with(prefix))
        return;
    std::string_view rest = text.substr(prefix.size());
    const size_t colon = rest.find(':');
    if (colon == std::string_view::npos)
        return;
    unsigned long long generation = 0;
    {
        const std::string digits(rest.substr(0, colon));
        try {
            generation = std::stoull(digits);
        } catch (...) {
            return;
        }
    }
    if (controller_ && generation != controller_->pageGeneration()) {
        if (!env_string("MOTE_KEYLOG").empty())
            LogLine("NATIVE drop stale message gen=" + std::to_string(generation)
                    + " expected=" + std::to_string(controller_->pageGeneration()));
        return;
    }
    if (controller_)
        controller_->handleMessage(rest.substr(colon + 1));
}

void Shell::resizeContent()
{
    if (!webview_ || !hwnd_)
        return;
    RECT client = {};
    GetClientRect(hwnd_, &client);
    // 与旧壳一致：WebView2 Bounds 使用客户区物理像素。
    webview_->resize(client.right - client.left, client.bottom - client.top);
}

void Shell::pageBecameReady()
{
    mote::perfMark("fenestra_win:page_ready_cb");
    if (controller_)
        LogLine("NATIVE ready gen=" + std::to_string(controller_->pageGeneration()));

    if (webview_) {
        webview_->eval(mote::js::enableStatusBar("win"));
        webview_->focus_webview();
        resizeContent();
        if (!drop_registered_) {
            const auto status = webview_->set_file_drop_handler(
                [this](std::vector<std::string> paths) { onNativeDrop(paths); });
            drop_registered_ = status == fns::kernel::Status::Ok;
            if (!drop_registered_)
                LogLine("NATIVE drop target unavailable");
        }
    }

    if (!pending_status_.empty()) {
        const std::string status = pending_status_;
        pending_status_.clear();
        showStatus(status);
    }
    updateTitle();
    rebuildMenu();

    static bool startup_command_scheduled = false;
    static bool open2_scheduled = false;
    static bool diagnostics_started = false;
    if (!startup_command_scheduled && !env_string("MOTE_COMMAND").empty()) {
        startup_command_scheduled = true;
        SetTimer(hwnd_, kStartupCommandTimer, 700, nullptr);
    }
    if (!open2_scheduled && !env_string("MOTE_OPEN2").empty()) {
        open2_scheduled = true;
        SetTimer(hwnd_, kOpen2Timer, 600, nullptr);
    }
    if (!diagnostics_started) {
        diagnostics_started = true;
        if (!env_string("MOTE_EVAL").empty()) {
            const std::string raw = env_string("MOTE_EVAL_DELAY");
            const double delay = !raw.empty() ? std::atof(raw.c_str()) : 700.0;
            SetTimer(hwnd_, kEvalTimer, static_cast<UINT>(delay < 0 ? 0 : delay), nullptr);
        }
        const std::string paths = env_string("MOTE_DROP");
        if (!paths.empty()) {
            size_t start = 0;
            while (start <= paths.size()) {
                const size_t end = paths.find(';', start);
                const std::string item = paths.substr(
                    start, end == std::string::npos ? std::string::npos : end - start);
                if (!item.empty())
                    drop_probe_paths_.push_back(item);
                if (end == std::string::npos)
                    break;
                start = end + 1;
            }
            if (!drop_probe_paths_.empty())
                SetTimer(hwnd_, kDropProbeTimer, 900, nullptr);
        }
    }
}

void Shell::applyViewState(const mote::ViewState &state)
{
    toc_on_ = state.toc;
    source_on_ = state.source;
    rebuildMenu();
    if (!env_string("MOTE_KEYLOG").empty())
        LogLine("NATIVE view toc=" + std::to_string(state.toc ? 1 : 0)
                + " source=" + std::to_string(state.source ? 1 : 0)
                + " zoom=" + std::to_string(state.zoom));
    if (std::abs(state.zoom - last_zoom_) > 0.001) {
        last_zoom_ = state.zoom;
        showStatus("缩放：" + std::to_string(
            static_cast<int>(std::lround(state.zoom * 100))) + "%");
    }
}

void Shell::rebuildMenu()
{
    MenuState state;
    state.toc = toc_on_;
    state.source = source_on_;
    state.dark = dark_mode_;
    state.follow_system = follow_system_;
    state.recent = recent_files().list();
    const auto menu = BuildMenu(state);
    const bool ok = runtime_->set_menu_bar(menu);
    const std::string invalid = fns::kernel::validate_menu(menu);
    LogLine(std::string("NATIVE menu ok=") + (ok ? "1" : "0") + " top="
            + std::to_string(menu.size()) + " invalid=" + invalid);
}

void Shell::performCommand(mote::CommandId command)
{
    if (!controller_)
        return;
    switch (command) {
    case mote::CommandId::New:
        prepareForReplace(AfterSave::NewDocument, {});
        break;
    case mote::CommandId::NewWindow:
        if (Shell *shell = app_.createWindow({}))
            shell->show();
        break;
    case mote::CommandId::Open:
        openDocument();
        break;
    case mote::CommandId::Save:
        beginSave(false);
        break;
    case mote::CommandId::SaveAs:
        beginSave(true);
        break;
    case mote::CommandId::ExportHtml:
        controller_->requestExportHtml(
            file_path_.empty() ? std::string("未命名") : file_name(file_path_));
        break;
    case mote::CommandId::ExportPdf:
        if (source_on_) {
            showStatus("源码模式下不能导出 PDF，先退出源码模式");
            break;
        }
        exportPdfPrompt();
        break;
    case mote::CommandId::Undo:
        controller_->undo();
        break;
    case mote::CommandId::Redo:
        controller_->redo();
        break;
    case mote::CommandId::Cut:
        controller_->clipboardCommand("cut");
        break;
    case mote::CommandId::Copy:
        controller_->clipboardCommand("copy");
        break;
    case mote::CommandId::Paste:
        controller_->clipboardCommand("paste");
        break;
    case mote::CommandId::SelectAll:
        evaluate("document.execCommand('selectAll');");
        break;
    case mote::CommandId::ToggleToc:
        controller_->toggleToc();
        break;
    case mote::CommandId::ToggleSource:
        controller_->toggleSource();
        break;
    case mote::CommandId::ToggleDark:
        follow_system_ = false;
        dark_mode_ = !dark_mode_;
        applyTheme();
        break;
    case mote::CommandId::FollowSystem:
        follow_system_ = !follow_system_;
        if (follow_system_)
            dark_mode_ = systemIsDark();
        applyTheme();
        break;
    case mote::CommandId::ZoomIn:
        controller_->zoomBy(1);
        break;
    case mote::CommandId::ZoomOut:
        controller_->zoomBy(-1);
        break;
    case mote::CommandId::ZoomReset:
        controller_->resetZoom();
        break;
    case mote::CommandId::Separator:
        break;
    default: {
        const mote::CommandSpec *spec = mote::findCommand(command);
        if (spec && !spec->formatAction.empty())
            controller_->applyFormat(spec->formatAction);
        break;
    }
    }
}

void Shell::handleTimer(UINT_PTR id)
{
    switch (id) {
    case kStartupCommandTimer:
        KillTimer(hwnd_, kStartupCommandTimer);
        runStartupCommand();
        break;
    case kOpen2Timer:
        KillTimer(hwnd_, kOpen2Timer);
        runOpen2();
        break;
    case kEvalTimer:
        KillTimer(hwnd_, kEvalTimer);
        runEvalProbe();
        break;
    case kDropProbeTimer:
        KillTimer(hwnd_, kDropProbeTimer);
        runDropProbe(drop_probe_paths_);
        drop_probe_paths_.clear();
        break;
    default:
        break;
    }
}

void Shell::handleSettingChange(WPARAM wparam, LPARAM lparam)
{
    (void)wparam;
    if (!follow_system_)
        return;
    if (lparam && wcscmp(reinterpret_cast<const wchar_t *>(lparam), L"ImmersiveColorSet") == 0) {
        dark_mode_ = systemIsDark();
        applyTheme();
    }
}

void Shell::runStartupCommand()
{
    const std::string name = env_string("MOTE_COMMAND");
    if (name.empty())
        return;
    struct Entry {
        const char *name;
        mote::CommandId command;
    };
    static const Entry table[] = {
        {"new", mote::CommandId::New},
        {"newwindow", mote::CommandId::NewWindow},
        {"open", mote::CommandId::Open},
        {"save", mote::CommandId::Save},
        {"saveas", mote::CommandId::SaveAs},
        {"export", mote::CommandId::ExportHtml},
        {"exportpdf", mote::CommandId::ExportPdf},
        {"undo", mote::CommandId::Undo},
        {"redo", mote::CommandId::Redo},
        {"cut", mote::CommandId::Cut},
        {"copy", mote::CommandId::Copy},
        {"paste", mote::CommandId::Paste},
        {"selectall", mote::CommandId::SelectAll},
        {"bold", mote::CommandId::FormatBold},
        {"italic", mote::CommandId::FormatItalic},
        {"inlinecode", mote::CommandId::FormatInlineCode},
        {"link", mote::CommandId::FormatLink},
        {"h1", mote::CommandId::FormatH1},
        {"h2", mote::CommandId::FormatH2},
        {"h3", mote::CommandId::FormatH3},
        {"paragraph", mote::CommandId::FormatParagraph},
        {"ul", mote::CommandId::FormatUl},
        {"ol", mote::CommandId::FormatOl},
        {"quote", mote::CommandId::FormatQuote},
        {"codeblock", mote::CommandId::FormatCodeBlock},
        {"table", mote::CommandId::FormatTable},
        {"hr", mote::CommandId::FormatHr},
        {"toc", mote::CommandId::ToggleToc},
        {"source", mote::CommandId::ToggleSource},
        {"dark", mote::CommandId::ToggleDark},
        {"follow", mote::CommandId::FollowSystem},
        {"zoomin", mote::CommandId::ZoomIn},
        {"zoomout", mote::CommandId::ZoomOut},
        {"zoomreset", mote::CommandId::ZoomReset},
    };
    for (const Entry &entry : table) {
        if (name == entry.name) {
            LogLine("NATIVE startup command=" + name);
            performCommand(entry.command);
            return;
        }
    }
    LogLine("NATIVE unknown startup command=" + name);
}

void Shell::runOpen2()
{
    const std::string path = env_string("MOTE_OPEN2");
    if (path.empty())
        return;
    mote::perfReset();
    openPath(path);
    mote::perfMark("fenestra_win:open2");
}

void Shell::runEvalProbe()
{
    const std::string script = env_string("MOTE_EVAL");
    if (script.empty() || !webview_)
        return;
    webview_->eval_with_result(script, [](const fns::kernel::EvalResult &result) {
        LogLine(std::string("NATIVE eval ok=") + (result.ok ? "1" : "0")
                + " value=" + result.value + " error=" + result.error);
    });
}

void Shell::runDropProbe(const std::vector<std::string> &paths)
{
    if (!controller_ || paths.empty())
        return;
    const bool accepted = controller_->acceptsNativeFileDrop(paths);
    const bool handled = accepted && controller_->handleNativeFileDrop(paths);
    LogLine(std::string("NATIVE drop accepted=") + (accepted ? "1" : "0")
            + " handled=" + (handled ? "1" : "0"));
}

bool Shell::hasClipboardImage() const
{
    return clipboard_has_image();
}

bool Shell::pasteClipboardImageShortcut()
{
    if (source_on_ || !controller_)
        return false;
    if (!hasClipboardImage())
        return false;
    controller_->clipboardCommand("paste");
    return true;
}

bool Shell::clipboardImage(std::vector<std::uint8_t> *bytes, std::string *mime)
{
    if (!bytes || !mime)
        return false;
    if (runtime_) {
        const auto png = runtime_->clipboard_image_png();
        if (png && !png->empty()) {
            bytes->assign(png->begin(), png->end());
            *mime = "image/png";
            return true;
        }
    }

    // Fenestra 只读剪贴板里的 PNG 格式；截图工具常只给 CF_DIB，这里补一条解码路径。
    if (!OpenClipboard(hwnd_))
        return false;
    bool ok = false;
    if (HANDLE handle = GetClipboardData(CF_DIB)) {
        if (const auto *data = static_cast<const std::uint8_t *>(GlobalLock(handle))) {
            const SIZE_T size = GlobalSize(handle);
            std::vector<std::uint8_t> dib(data, data + size);
            GlobalUnlock(handle);
            std::vector<std::uint8_t> png;
            if (encode_dib_to_png(dib, &png) && !png.empty()) {
                *bytes = std::move(png);
                *mime = "image/png";
                ok = true;
            }
        }
    }
    CloseClipboard();
    return ok;
}

void Shell::openDocument()
{
    prepareForReplace(AfterSave::OpenDialog, {});
}

void Shell::openPath(const std::string &path)
{
    if (path.empty())
        return;
    std::string resolved = path;
    try {
        resolved = wide_to_utf8(std::filesystem::absolute(
            std::filesystem::path(utf8_to_wide(path))).wstring());
    } catch (...) {
    }
    std::string text;
    if (!read_text_file(resolved, &text)) {
        MoteAlert(hwnd_, L"无法打开", "读取文件失败：\n" + resolved);
        return;
    }
    file_path_ = resolved;
    last_dir_ = parent_dir(resolved);
    last_text_ = text;
    crlf_ = text.find("\r\n") != std::string::npos;
    save_as_requested_ = false;
    LogLine("NATIVE open path=" + resolved);
    if (controller_)
        controller_->setMarkdown(text, last_dir_);
    recent_files().add(resolved);
    updateTitle();
    rebuildMenu();
    showStatus("已打开：" + resolved);
}

bool Shell::isShowingPath(const std::string &path) const
{
    return !file_path_.empty() && same_path(file_path_, path);
}

void Shell::startBlank()
{
    file_path_.clear();
    last_dir_.clear();
    last_text_.clear();
    crlf_ = false;
    save_as_requested_ = false;
    blank_load_ = true;
    if (controller_)
        controller_->startBlank();
    updateTitle();
}

void Shell::startNewDocument()
{
    file_path_.clear();
    last_dir_.clear();
    last_text_.clear();
    crlf_ = false;
    save_as_requested_ = false;
    if (controller_)
        controller_->newDocument();
    updateTitle();
    showStatus("新建文档");
}

void Shell::beginSave(bool save_as)
{
    if (!controller_)
        return;
    if (!save_as && !file_path_.empty() && !controller_->dirty()) {
        showStatus("没有需要保存的修改");
        return;
    }
    save_as_requested_ = save_as;
    controller_->requestSnapshot();
}

void Shell::saveText(const std::string &text)
{
    if (!controller_)
        return;
    std::string path = file_path_;
    if (path.empty() || save_as_requested_) {
        const std::string dir = last_dir_.empty() ? documents_dir() : last_dir_;
        const std::string suggested = path.empty() ? dir + "\\未命名.md" : path;
        const std::string forced = env_string("MOTE_SAVE_AS");
        path = !forced.empty() ? forced
                               : MoteSaveDialog(hwnd_, L"另存为", suggested, L"md");
        if (path.empty()) {
            resetAfterSave();
            return;
        }
        path = with_extension(path, "md");
    } else {
        const std::string retry = env_string("MOTE_SAVE_RETRY");
        if (!retry.empty())
            path = retry;
    }

    save_as_requested_ = false;
    if (!writeText(text, path)) {
        resetAfterSave();
        return;
    }
    file_path_ = path;
    last_dir_ = parent_dir(path);
    last_text_ = text;
    LogLine("NATIVE saved path=" + path);
    controller_->notifySaved(text);
    controller_->setBaseDir(last_dir_);
    updateTitle();
    recent_files().add(path);
    rebuildMenu();
    showStatus("已保存：" + path);
    runAfterSave();
}

bool Shell::writeText(const std::string &text, const std::string &path)
{
    std::string text_out = text;
    if (crlf_) {
        std::string crlf_text;
        crlf_text.reserve(text.size() + text.size() / 20);
        for (const char ch : text) {
            if (ch == '\n' && (crlf_text.empty() || crlf_text.back() != '\r'))
                crlf_text.push_back('\r');
            crlf_text.push_back(ch);
        }
        text_out = std::move(crlf_text);
    }
    if (write_text_file(path, text_out))
        return true;
    MoteAlert(hwnd_, L"保存失败", "无法写入文件：\n" + path);
    return false;
}

void Shell::exportHtmlReady(const std::string &html)
{
    const std::string base = !file_path_.empty() ? parent_dir(file_path_)
        : (!last_dir_.empty() ? last_dir_ : documents_dir());
    int missing = 0;
    const std::string inlined = MoteInlineLocalImages(html, base, &missing);

    std::string title = file_path_.empty() ? std::string("未命名") : file_name(file_path_);
    const size_t dot = title.find_last_of('.');
    if (dot != std::string::npos)
        title = title.substr(0, dot);
    const std::string forced = env_string("MOTE_HTML_AS");
    std::string path = forced;
    if (path.empty())
        path = MoteSaveDialog(hwnd_, L"导出 HTML", base + "\\" + title + ".html", L"html");
    if (path.empty())
        return;
    path = with_extension(path, "html");
    if (!write_text_file(path, inlined)) {
        MoteAlert(hwnd_, L"导出失败", "无法写入文件：\n" + path);
        return;
    }
    showStatus(missing > 0
        ? "已导出 HTML（" + std::to_string(missing) + " 张图片缺失）：" + path
        : "已导出 HTML：" + path);
}

void Shell::exportPdfPrompt()
{
    if (!controller_)
        return;
    if (file_path_.empty()) {
        after_save_ = AfterSave::ExportPdf;
        beginSave(true);
        return;
    }
    const std::string forced = env_string("MOTE_PDF_AS");
    std::string path = forced;
    if (path.empty()) {
        const std::string suggested = with_extension(file_path_, "pdf");
        path = MoteSaveDialog(hwnd_, L"导出 PDF", suggested, L"pdf");
    }
    if (path.empty())
        return;
    path = with_extension(path, "pdf");
    showStatus("正在导出 PDF…");
    controller_->requestExportPdf(path);
}

void Shell::exportPdfRequested(const std::string &path)
{
    if (!webview_) {
        MoteAlert(hwnd_, L"导出失败", "WebView 尚未就绪。");
        return;
    }
    std::error_code ec;
    std::filesystem::remove(std::filesystem::path(utf8_to_wide(path)), ec);
    LogLine("NATIVE export pdf path=" + path);

    PdfHost host;
    host.evaluate = [this](const std::string &script,
                           std::function<void(bool, const std::string &)> callback) {
        webview_->eval_with_result(
            script, [callback = std::move(callback)](const fns::kernel::EvalResult &result) {
                // MoteExportPdf 的 pdfEnd() 传空回调；不能对空 std::function 发调用，
                // 否则异步结果回来时会 std::bad_function_call 直接终止进程。
                if (callback)
                    callback(result.ok, result.value);
            });
    };
    host.print = [this](const std::string &target, double scale,
                        std::function<void(bool)> callback) {
        // Fenestra 的 Windows 后端不暴露 A4/缩放参数，PrintToPdf 走默认页面设置。
        if (std::abs(scale - 1.0) > 0.001)
            LogLine("NATIVE pdf scale ignored: " + std::to_string(scale));
        if (!webview_->export_pdf(target,
                [callback](const fns::kernel::PdfExportResult &result) {
                    if (callback)
                        callback(result.ok);
                }))
            if (callback)
                callback(false);
    };
    MoteExportPdf(host, path, [this, path](bool ok, const std::string &message) {
        LogLine(std::string("NATIVE pdf ok=") + (ok ? "1" : "0") + " path=" + path
                + " message=" + message);
        if (ok) {
            showStatus("已导出 PDF：" + path);
            return;
        }
        MoteAlert(hwnd_, L"导出失败", message);
        showStatus("PDF 导出失败");
    });
}

void Shell::showStatus(const std::string &text)
{
    if (controller_ && controller_->pageReady()) {
        pending_status_.clear();
        evaluate(mote::js::statusMessage(text));
    } else {
        pending_status_ = text;
    }
}

void Shell::openExternal(const std::string &url)
{
    std::string target = url;
    if (target.empty() || target[0] == '#')
        return;
    if (target.rfind("http://", 0) == 0 || target.rfind("https://", 0) == 0
        || target.rfind("mailto:", 0) == 0) {
        ShellExecuteW(nullptr, L"open", utf8_to_wide(target).c_str(), nullptr, nullptr,
                      SW_SHOWNORMAL);
        return;
    }
    if (target.rfind("file://", 0) == 0)
        target = url_to_local_path(target.substr(7));
    else if (target.rfind("file:", 0) == 0)
        target = url_to_local_path(target.substr(5));
    if (target.find("://") != std::string::npos) {
        showStatus("不支持打开的链接类型：" + target);
        return;
    }
    if (target.size() > 1 && target[1] != ':')
        target = last_dir_ + "\\" + target;
    std::error_code ec;
    if (!std::filesystem::exists(std::filesystem::path(utf8_to_wide(target)), ec)) {
        MoteAlert(hwnd_, L"链接目标不存在", "找不到链接指向的文件：\n" + target);
        return;
    }
    if (mote::isMarkdownPath(target)) {
        prepareForReplace(AfterSave::OpenPath, target);
        return;
    }
    ShellExecuteW(nullptr, L"open", utf8_to_wide(target).c_str(), nullptr, nullptr,
                  SW_SHOWNORMAL);
}

void Shell::applyTheme()
{
    if (controller_)
        controller_->setTheme(dark_mode_ ? "dark" : "light");
    rebuildMenu();
}

bool Shell::systemIsDark() const
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                      KEY_QUERY_VALUE, &key)
        != ERROR_SUCCESS)
        return false;
    DWORD value = 1;
    DWORD size = sizeof(value);
    DWORD type = 0;
    const bool ok = RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, &type,
                                     reinterpret_cast<LPBYTE>(&value), &size)
            == ERROR_SUCCESS
        && type == REG_DWORD;
    RegCloseKey(key);
    return ok && value == 0;
}

void Shell::prepareForReplace(AfterSave after, const std::string &path,
                              const std::string &text)
{
    after_save_ = after;
    after_save_path_ = path;
    after_save_text_ = text;
    if (!controller_ || !controller_->dirty()) {
        runAfterSave();
        return;
    }
    switch (MoteConfirmUnsaved(hwnd_, utf8_to_wide(displayName()))) {
    case MoteSaveChoice::Cancel:
        resetAfterSave();
        break;
    case MoteSaveChoice::Discard:
        runAfterSave();
        break;
    case MoteSaveChoice::Save:
        controller_->requestSnapshot();
        break;
    }
}

void Shell::runAfterSave()
{
    const AfterSave after = after_save_;
    const std::string path = after_save_path_;
    const std::string text = after_save_text_;
    resetAfterSave();
    switch (after) {
    case AfterSave::None:
        break;
    case AfterSave::OpenDialog: {
        const std::string initial = last_dir_.empty() ? documents_dir() : last_dir_;
        const std::string chosen = MoteOpenMarkdownDialog(hwnd_, initial);
        if (!chosen.empty())
            openPath(chosen);
        break;
    }
    case AfterSave::OpenPath:
        openPath(path);
        break;
    case AfterSave::NewDocument:
        startNewDocument();
        break;
    case AfterSave::CloseWindow:
        finishClose();
        break;
    case AfterSave::Quit:
        app_.requestQuit(this);
        break;
    case AfterSave::ExportPdf:
        exportPdfPrompt();
        break;
    case AfterSave::DropText:
        file_path_.clear();
        last_dir_.clear();
        last_text_ = text;
        crlf_ = false;
        if (controller_)
            controller_->setMarkdown(text, std::string());
        updateTitle();
        showStatus("已打开拖入的文本");
        break;
    }
}

void Shell::resetAfterSave()
{
    after_save_ = AfterSave::None;
    after_save_path_.clear();
    after_save_text_.clear();
}

void Shell::dropReceived(const std::string &name, const std::string &text)
{
    (void)name;
    prepareForReplace(AfterSave::DropText, {}, text);
}

void Shell::fileDropRequested(const std::string &path)
{
    if (!path.empty())
        app_.openRequestedPath(path);
}

void Shell::onNativeDrop(const std::vector<std::string> &paths)
{
    const bool debug = !env_string("MOTE_KEYLOG").empty();
    if (debug)
        LogLine("NATIVE drop count=" + std::to_string(paths.size())
                + (paths.empty() ? std::string() : " first=" + paths.front()));
    if (!controller_)
        return;
    const bool accepted = controller_->acceptsNativeFileDrop(paths);
    if (debug)
        LogLine(std::string("NATIVE drop accepted=") + (accepted ? "1" : "0"));
    if (!accepted) {
        if (debug)
            LogLine("NATIVE drop rejected");
        return;
    }
    const bool handled = controller_->handleNativeFileDrop(paths);
    if (debug)
        LogLine(std::string("NATIVE drop handled=") + (handled ? "1" : "0"));
}

bool Shell::requestClose()
{
    if (dirty()) {
        switch (MoteConfirmUnsaved(hwnd_, utf8_to_wide(displayName()))) {
        case MoteSaveChoice::Cancel:
            return false;
        case MoteSaveChoice::Save:
            after_save_ = AfterSave::CloseWindow;
            controller_->requestSnapshot();
            return false;
        case MoteSaveChoice::Discard:
            break;
        }
    }
    if (app_.visibleShellCount() <= 1) {
        app_.requestQuit(this);
        return true;
    }
    hideWindow();
    return true;
}

bool Shell::confirmQuit()
{
    if (!dirty())
        return true;
    switch (MoteConfirmUnsaved(hwnd_, utf8_to_wide(displayName()))) {
    case MoteSaveChoice::Cancel:
        return false;
    case MoteSaveChoice::Discard:
        return true;
    case MoteSaveChoice::Save:
        after_save_ = AfterSave::Quit;
        controller_->requestSnapshot();
        return false;
    }
    return false;
}

void Shell::finishClose()
{
    if (app_.visibleShellCount() <= 1)
        app_.requestQuit(this);
    else
        hideWindow();
}

// ---- App ----

App::App(fns::kernel::Runtime &runtime) : runtime_(runtime)
{
    g_app = this;
}

App::~App()
{
    shells_.clear();
    by_window_.clear();
    if (g_app == this)
        g_app = nullptr;
}

Shell *App::createFirstShell(const std::string &pending_path)
{
    return createShellForIndex(0, pending_path);
}

Shell *App::createShellForIndex(std::size_t index, const std::string &pending_path)
{
    const HWND hwnd = findUnclaimedWindow();
    if (!hwnd) {
        LogLine("NATIVE no Fenestra window found for index " + std::to_string(index));
        return nullptr;
    }
    auto shell = std::make_unique<Shell>(*this, index, hwnd, pending_path);
    Shell *raw = shell.get();
    shells_.push_back(std::move(shell));
    by_window_[hwnd] = raw;
    return raw;
}

Shell *App::createWindow(const std::string &pending_path)
{
    fns::kernel::WindowOptions options;
    options.title = "Mote";
    options.width = kDefaultWidth;
    options.height = kDefaultHeight;
    if (!runtime_.create_window(options)) {
        LogLine("NATIVE create_window failed");
        return nullptr;
    }
    return createShellForIndex(runtime_.window_count() - 1, pending_path);
}

void App::openRequestedPath(const std::string &path)
{
    if (path.empty())
        return;
    const std::string resolved = canonical_path(path);
    for (const auto &shell : shells_) {
        if (shell->isShowingPath(resolved)) {
            shell->show();
            return;
        }
    }
    if (Shell *shell = createWindow(resolved))
        shell->show();
    else
        MoteAlert(activeShell() ? activeShell()->hwnd() : nullptr, L"打开失败",
                  "无法打开：\n" + path);
}

void App::onMenuCommand(std::string_view id)
{
    Shell *shell = activeShell();
    if (!shell)
        return;
    const std::string command(id);
    if (command == "app.exit") {
        requestQuit(nullptr);
        return;
    }
    if (command == "app.about") {
        show_about_dialog(shell->hwnd());
        return;
    }
    if (command == "app.checkUpdate") {
        mote::win::check_for_updates_now(shell->hwnd());
        return;
    }
    if (command == "recent.clear") {
        recent_files().clear();
        shell->rebuildMenu();
        return;
    }
    if (command.rfind("recent:", 0) == 0) {
        const int index = std::atoi(command.c_str() + 7);
        const auto list = recent_files().list();
        if (index >= 0 && static_cast<std::size_t>(index) < list.size())
            openRequestedPath(list[static_cast<std::size_t>(index)]);
        return;
    }
    const int tag = std::atoi(command.c_str());
    if (tag > 0)
        shell->performCommand(static_cast<mote::CommandId>(tag));
}

void App::onForwardedArgs(std::string_view json)
{
    mote::JsonValue parsed;
    if (!mote::parseJson(json, parsed) || !parsed.isArray())
        return;
    for (const auto &value : parsed.asArray()) {
        if (!value.isString())
            continue;
        const std::string arg = value.asString();
        if (arg.empty() || arg[0] == '-')
            continue;
        openRequestedPath(arg);
    }
}

Shell *App::activeShell()
{
    if (active_)
        return active_;
    for (const auto &shell : shells_) {
        if (shell->visible())
            return shell.get();
    }
    return shells_.empty() ? nullptr : shells_.front().get();
}

Shell *App::shellForWindow(HWND hwnd)
{
    const auto it = by_window_.find(hwnd);
    return it == by_window_.end() ? nullptr : it->second;
}

void App::setActive(Shell *shell)
{
    if (shell)
        active_ = shell;
}

void App::onShellHidden(Shell *shell)
{
    if (active_ != shell)
        return;
    active_ = nullptr;
    for (const auto &candidate : shells_) {
        if (candidate.get() != shell && candidate->visible()) {
            active_ = candidate.get();
            break;
        }
    }
}

void App::requestQuit(Shell *skip)
{
    if (quitting_)
        return;
    for (const auto &shell : shells_) {
        if (shell.get() == skip || !shell->visible())
            continue;
        if (!shell->dirty())
            continue;
        if (!shell->confirmQuit())
            return;
    }
    quitting_ = true;
    runtime_.quit();
}

std::size_t App::visibleShellCount() const
{
    std::size_t count = 0;
    for (const auto &shell : shells_) {
        if (shell->visible())
            ++count;
    }
    return count;
}

void App::startUpdater()
{
    mote::win::set_update_hooks(
        [this] {
            Shell *shell = activeShell();
            return shell && shell->dirty();
        },
        [this] { requestQuit(nullptr); });
    for (const auto &shell : shells_) {
        if (shell->visible()) {
            updater_hwnd_ = shell->hwnd();
            break;
        }
    }
    if (!updater_hwnd_ && !shells_.empty())
        updater_hwnd_ = shells_.front()->hwnd();
    if (updater_hwnd_)
        mote::win::start_update_checker(updater_hwnd_);
}

bool App::handleUpdaterMessage(HWND hwnd, LPARAM lparam)
{
    return mote::win::handle_update_message(hwnd, lparam);
}

HWND App::findUnclaimedWindow()
{
    struct Context {
        const std::unordered_map<HWND, Shell *> *map;
        HWND found;
    };
    Context context{&by_window_, nullptr};
    EnumWindows(
        [](HWND hwnd, LPARAM lparam) -> BOOL {
            wchar_t cls[64] = {};
            if (GetClassNameW(hwnd, cls, 64) == 0)
                return TRUE;
            if (wcscmp(cls, kFenestraWindowClass) != 0)
                return TRUE;
            auto *ctx = reinterpret_cast<Context *>(lparam);
            if (ctx->map->find(hwnd) == ctx->map->end()) {
                ctx->found = hwnd;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&context));
    return context.found;
}

} // namespace mote::fwin
