#pragma once

#include <string>

namespace mote::fwin {

// 把 editor.html/css/js 组装成磁盘页面；返回带 #g<generation> 的 file:// URL。
// base_dir 为空或位于 %USERPROFILE% 内时页面写 %TEMP%\MoteNativeFenestra（稳定目录，
// 换目录只改 <base>）；越界目录写进该目录本身，由 core 触发重载兜底。
// window_index 用于区分多窗口各自的页面文件，避免互相覆盖。
std::wstring WritePage(const std::string &base_dir, unsigned long long generation,
                       bool blank_start, int window_index);

// 开发态：MOTE_DEV_URL 非空时返回指向 Vite dev server 的页面 URL（带 #g<generation>）。
// 返回空串表示未启用开发态，调用方应继续走 WritePage。
std::wstring DevPageUrl(const std::string &base_dir, unsigned long long generation,
                        bool blank_start);

} // namespace mote::fwin
