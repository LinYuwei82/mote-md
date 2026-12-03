#include "mote_fenestra_win_page.h"

#include "env.h"
#include "win_encoding/encoding.h"

#include <windows.h>
#include <shlwapi.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <cstring>

namespace mote::fwin {
namespace {

using win_encoding::utf8_to_wide;
using win_encoding::wide_to_utf8;

// 页面消息桥：把 editor.js 的 window.webkit.messageHandlers.mote 接到 WebView2。
// 消息统一包一层 "mote:<页面代次>:<JSON>"，外壳据此丢弃旧页面迟到的消息
// （Fenestra 的 on_message 不提供 source/frame URL）。
const char kBridgeScript[] = R"JS(
(function () {
  if (window.__moteFenestraBridge) return;
  window.__moteFenestraBridge = true;
  function generation() {
    var m = /^#g(\d+)/.exec(location.hash || '');
    return m ? m[1] : '0';
  }
  function post(message) {
    var payload = (typeof message === 'string') ? message : JSON.stringify(message);
    try { window.chrome.webview.postMessage('mote:' + generation() + ':' + payload); } catch (e) {}
  }
  window.webkit = window.webkit || {};
  window.webkit.messageHandlers = window.webkit.messageHandlers || {};
  window.webkit.messageHandlers.mote = { postMessage: post };
  if (window.chrome && window.chrome.webview) {
    window.chrome.webview.addEventListener('message', function (event) {
      var data = event.data;
      if (typeof data === 'string') {
        try { data = JSON.parse(data); } catch (e) { return; }
      }
      if (data && data.__mote === 'setMarkdown' && window.mote)
        window.mote.setMarkdown(data.text);
    });
  }
})();
)JS";

std::wstring exe_directory()
{
    wchar_t buffer[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    std::wstring path(buffer, length);
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(0, slash);
}

std::string read_file(const std::wstring &path)
{
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    if (!file)
        return std::string();
    return std::string(std::istreambuf_iterator<char>(file),
                       std::istreambuf_iterator<char>());
}

bool write_file(const std::wstring &path, const std::string &bytes)
{
    std::ofstream file(std::filesystem::path(path),
                       std::ios::binary | std::ios::trunc);
    if (!file)
        return false;
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return file.good();
}

void replace_all(std::string &text, const std::string &needle, const std::string &value)
{
    if (needle.empty())
        return;
    size_t position = 0;
    while ((position = text.find(needle, position)) != std::string::npos) {
        text.replace(position, needle.size(), value);
        position += value.size();
    }
}

std::string html_escape(const std::string &text)
{
    std::string escaped;
    escaped.reserve(text.size());
    for (const char ch : text) {
        switch (ch) {
        case '&': escaped += "&amp;"; break;
        case '"': escaped += "&quot;"; break;
        case '<': escaped += "&lt;"; break;
        case '>': escaped += "&gt;"; break;
        default: escaped += ch; break;
        }
    }
    return escaped;
}

std::string base64_encode(const std::string &bytes)
{
    static const char table[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((bytes.size() + 2) / 3) * 4);
    size_t index = 0;
    while (index + 2 < bytes.size()) {
        const unsigned int value = (static_cast<unsigned char>(bytes[index]) << 16)
            | (static_cast<unsigned char>(bytes[index + 1]) << 8)
            | static_cast<unsigned char>(bytes[index + 2]);
        out += table[(value >> 18) & 0x3F];
        out += table[(value >> 12) & 0x3F];
        out += table[(value >> 6) & 0x3F];
        out += table[value & 0x3F];
        index += 3;
    }
    if (index < bytes.size()) {
        const unsigned int value = (static_cast<unsigned char>(bytes[index]) << 16)
            | (index + 1 < bytes.size() ? static_cast<unsigned char>(bytes[index + 1]) << 8 : 0);
        out += table[(value >> 18) & 0x3F];
        out += table[(value >> 12) & 0x3F];
        out += index + 1 < bytes.size() ? table[(value >> 6) & 0x3F] : '=';
        out += '=';
    }
    return out;
}

bool inline_proto_enabled()
{
    const std::string text = env_value("MOTE_INLINE_PROTO");
    return text != "0" && text != "false" && text != "off";
}

// 路径转 URL：保留 / 分段，反斜杠统一成 /，其余按 UTF-8 字节百分号转义。
// dev server 会把整段 pathname 解码后再落盘，所以 / 不能被编码。
std::string percent_encode_path(const std::string &text)
{
    static const char digits[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(text.size());
    for (const char raw : text) {
        const unsigned char ch = static_cast<unsigned char>(raw);
        if (raw == '\\') {
            out.push_back('/');
            continue;
        }
        const bool plain = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')
            || (ch >= '0' && ch <= '9') || raw == '-' || raw == '_' || raw == '.'
            || raw == '~' || raw == '/';
        if (plain) {
            out.push_back(raw);
            continue;
        }
        out.push_back('%');
        out.push_back(digits[ch >> 4]);
        out.push_back(digits[ch & 0x0F]);
    }
    return out;
}

std::wstring file_url_for_path(const std::wstring &path)
{
    wchar_t url[2048] = {};
    DWORD length = 2048;
    if (FAILED(UrlCreateFromPathW(path.c_str(), url, &length, 0)))
        return std::wstring();
    return std::wstring(url);
}

std::string directory_url(const std::string &directory)
{
    const std::wstring wide = utf8_to_wide(directory);
    wchar_t url[2048] = {};
    DWORD length = 2048;
    std::string result;
    if (SUCCEEDED(UrlCreateFromPathW(wide.c_str(), url, &length, 0)))
        result = wide_to_utf8(url);
    if (result.empty())
        return result;
    if (result.back() != '/')
        result += '/';
    return result;
}

std::wstring file_stamp(const std::wstring &path)
{
    std::error_code sec;
    const auto size = std::filesystem::file_size(path, sec);
    if (sec)
        return std::wstring();
    std::error_code tec;
    const auto time = std::filesystem::last_write_time(path, tec);
    const long long count = tec ? 0 : static_cast<long long>(time.time_since_epoch().count());
    return std::to_wstring(size) + L"-" + std::to_wstring(count);
}

bool ensure_asset_copy(const std::wstring &src, const std::wstring &dst)
{
    std::error_code sec;
    const auto size = std::filesystem::file_size(src, sec);
    if (sec)
        return false;
    std::error_code dec;
    const auto have = std::filesystem::file_size(dst, dec);
    if (!dec && have == size)
        return true;
    return CopyFileW(src.c_str(), dst.c_str(), FALSE) != FALSE;
}

bool under_profile(const std::wstring &dir)
{
    wchar_t buffer[MAX_PATH] = {};
    const DWORD length = GetEnvironmentVariableW(L"USERPROFILE", buffer, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return false;
    std::wstring root(buffer);
    while (!root.empty() && root.back() == L'\\')
        root.pop_back();
    if (dir.size() < root.size() || _wcsnicmp(dir.c_str(), root.c_str(), root.size()) != 0)
        return false;
    return dir.size() == root.size() || dir[root.size()] == L'\\';
}

std::wstring stable_page_dir()
{
    wchar_t temp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, temp);
    std::wstring directory(temp);
    while (!directory.empty() && directory.back() == L'\\')
        directory.pop_back();
    directory += L"\\MoteNativeFenestra";
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    return directory;
}

std::string font_face_css_url(const std::string &url)
{
    return "@font-face{font-family:'JetBrains Mono';src:url(\"" + url
        + "\") format('truetype');font-weight:300;font-style:normal;font-display:block;}";
}

std::string font_face_css_inline(const std::wstring &font_path)
{
    const std::string font = read_file(font_path);
    if (font.empty())
        return std::string();
    return "@font-face{font-family:'JetBrains Mono';src:url(data:font/ttf;base64,"
        + base64_encode(font)
        + ") format('truetype');font-weight:300;font-style:normal;font-display:block;}";
}

} // namespace

std::wstring DevPageUrl(const std::string &base_dir, unsigned long long generation,
                        bool blank_start)
{
    std::string url = env_value("MOTE_DEV_URL");
    if (url.empty())
        return std::wstring();
    if (url.find("editor.html") == std::string::npos) {
        if (url.back() != '/')
            url += '/';
        url += "editor.html";
    }
    url += (url.find('?') == std::string::npos) ? '?' : '&';
    url += "shell=win";
    if (!base_dir.empty())
        url += "&base=" + percent_encode_path(base_dir);
    if (blank_start)
        url += "&blank=1";
    url += "#g" + std::to_string(generation);
    return utf8_to_wide(url);
}

std::wstring WritePage(const std::string &base_dir, unsigned long long generation,
                       bool blank_start, int window_index)
{
    const std::wstring web_dir = exe_directory() + L"\\web";
    std::string page = read_file(web_dir + L"\\editor.html");
    const std::string css = read_file(web_dir + L"\\editor.css");
    const std::string js = read_file(web_dir + L"\\editor.js");
    if (page.empty() || css.empty() || js.empty())
        return std::wstring();

    const std::wstring base_w = utf8_to_wide(base_dir);
    const bool stable_assets = base_dir.empty() || under_profile(base_w);
    std::wstring directory;
    if (stable_assets) {
        directory = stable_page_dir();
    } else {
        directory = base_w;
    }

    // mermaid.min.js（3MB 级）不内联：稳定目录按「大小 + mtime」命名复用，
    // 越界目录按进程号落一份，升级后自动换新文件。
    const std::wstring mermaid_src = web_dir + L"\\mermaid.min.js";
    std::string mermaid_stub;
    std::error_code mec;
    const auto mermaid_size = std::filesystem::file_size(mermaid_src, mec);
    if (!mec && mermaid_size > 0) {
        std::wstring mermaid_path;
        if (stable_assets) {
            const std::wstring stamp = file_stamp(mermaid_src);
            if (!stamp.empty()) {
                mermaid_path = directory + L"\\.mote-mermaid-" + stamp + L".js";
                if (!ensure_asset_copy(mermaid_src, mermaid_path))
                    mermaid_path.clear();
            }
        } else {
            mermaid_path = directory + L"\\.mote-mermaid-"
                + std::to_wstring(GetCurrentProcessId()) + L".js";
            std::error_code pec;
            const auto have = std::filesystem::file_size(mermaid_path, pec);
            if (pec || have != mermaid_size)
                std::filesystem::copy_file(mermaid_src, mermaid_path,
                    std::filesystem::copy_options::overwrite_existing, pec);
        }
        if (!mermaid_path.empty()) {
            const std::string source = wide_to_utf8(file_url_for_path(mermaid_path));
            if (!source.empty())
                mermaid_stub = "window.MOTE_MERMAID_SRC=\"" + source + "\";";
        }
    }

    // 字体同样走外部文件：稳定目录按大小 + mtime 复用；越界目录退回 base64 内联，
    // 避免把 276KB 字体再拷进用户文档目录。
    std::string style;
    const std::wstring font_src = exe_directory() + L"\\fonts\\JetBrainsMono-Light.ttf";
    if (stable_assets) {
        const std::wstring stamp = file_stamp(font_src);
        if (!stamp.empty()) {
            const std::wstring font_path = directory + L"\\.mote-font-" + stamp + L".ttf";
            ensure_asset_copy(font_src, font_path);
            const std::string source = wide_to_utf8(file_url_for_path(font_path));
            if (!source.empty())
                style = font_face_css_url(source);
        }
    } else {
        style = font_face_css_inline(font_src);
    }
    style += css;

    replace_all(page, "__MOTE_CSS__", style);
    replace_all(page, "__MOTE_MERMAID__", mermaid_stub);
    const std::string flag = inline_proto_enabled()
        ? "window.MOTE_INLINE_PROTO=true;"
        : "window.MOTE_INLINE_PROTO=false;";
    const std::string perf_flag = env_value("MOTE_PERF").empty() ? "" : "window.MOTE_PERF=true;";
    const std::string blank_flag = blank_start ? "window.MOTE_START_BLANK=true;" : "";
    replace_all(page, "__MOTE_JS__", flag + perf_flag + blank_flag + js);

    // 消息桥必须在 editor.js 之前定义（editor.js 在 body 末尾执行）。
    const size_t head = page.find("<head>");
    if (head != std::string::npos) {
        page.insert(head + 6, std::string("<script>") + kBridgeScript + "</script>");
    }

    if (!base_dir.empty()) {
        const std::string base = html_escape(directory_url(base_dir));
        const size_t head_end = page.find("</head>");
        if (!base.empty() && head_end != std::string::npos)
            page.insert(head_end, "<base href=\"" + base + "\">");
    }

    const std::wstring page_path = directory + L"\\.mote-preview-"
        + std::to_wstring(GetCurrentProcessId()) + L"-"
        + std::to_wstring(window_index) + L".html";
    if (!write_file(page_path, page))
        return std::wstring();

    std::wstring url = file_url_for_path(page_path);
    if (url.empty())
        return std::wstring();
    url += L"#g" + std::to_wstring(generation);
    return url;
}

} // namespace mote::fwin
