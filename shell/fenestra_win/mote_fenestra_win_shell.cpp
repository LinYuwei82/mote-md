#include "mote_fenestra_win_shell.h"

#include "mote_fenestra_win_menu.h"
#include "mote_fenestra_win_page.h"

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

#include "mote_fenestra_win_support.inc"

#include "mote_fenestra_win_settings.inc"

LRESULT CALLBACK ShellSubclassProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
                                   UINT_PTR subclass_id, DWORD_PTR ref_data);

} // namespace

#include "mote_fenestra_win_host.inc"

#include "mote_fenestra_win_keyboard.inc"

#include "mote_fenestra_win_window.inc"
#include "mote_fenestra_win_commands.inc"
#include "mote_fenestra_win_startup.inc"
#include "mote_fenestra_win_clipboard.inc"
#include "mote_fenestra_win_document.inc"
#include "mote_fenestra_win_export.inc"
#include "mote_fenestra_win_appearance.inc"
#include "mote_fenestra_win_close.inc"
#include "mote_fenestra_win_app.inc"

} // namespace mote::fwin
