#include "mote_fenestra_win_shell.h"

#include "core/perf.h"
#include "fns/kernel/platform.h"
#include "fns/kernel/runtime.h"
#include "fns/kernel/single_instance.h"
#include "updater_win.h"
#include "win_encoding/encoding.h"

#include <windows.h>
#include <shellapi.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

std::vector<std::string> startup_args()
{
    std::vector<std::string> args;
    int count = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!argv)
        return args;
    for (int i = 1; i < count; ++i)
        args.push_back(win_encoding::wide_to_utf8(argv[i]));
    LocalFree(argv);
    return args;
}

std::string first_path_arg(const std::vector<std::string> &args)
{
    for (const std::string &arg : args) {
        if (!arg.empty() && arg[0] != '-')
            return arg;
    }
    return std::string();
}

// 关于页动作（检查更新…）需要活动窗口的 HWND；App 在 wWinMain 装配后填入。
mote::fwin::App *g_app = nullptr;

// 关于页只读快照：直接映射更新引擎的最近一次结论，不触发检查（同 mac 模式）。
fns::kernel::AboutUpdateStatus CurrentAboutUpdateStatus()
{
    fns::kernel::AboutUpdateStatus status;
    status.current_version = MOTE_VERSION;
    const mote::UpdateCheckSnapshot snapshot = mote::win::last_update_snapshot();
    status.last_checked_at = snapshot.checked_at;
    status.available_version = snapshot.available_version;
    status.last_error = snapshot.error;
    status.has_update = snapshot.outcome == mote::UpdateCheckOutcome::UpdateAvailable;
    switch (snapshot.outcome) {
    case mote::UpdateCheckOutcome::NotChecked:
        status.last_result = fns::kernel::UpdateCheckResult::NotChecked;
        break;
    case mote::UpdateCheckOutcome::UpToDate:
        status.last_result = fns::kernel::UpdateCheckResult::UpToDate;
        break;
    case mote::UpdateCheckOutcome::UpdateAvailable:
        status.last_result = fns::kernel::UpdateCheckResult::UpdateAvailable;
        break;
    case mote::UpdateCheckOutcome::Failed:
        status.last_result = fns::kernel::UpdateCheckResult::Failed;
        break;
    }
    return status;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    mote::perfReset();
    const std::vector<std::string> args = startup_args();

    fns::kernel::RuntimeConfig config;
    config.window.title = "Mote";
    config.window.width = 1180;
    config.window.height = 820;
    config.window.resizable = true;
    config.start_url.clear();
    // 首窗口先给一个空文档；EditorController 随后用稳定缓存页替换它。
    config.start_html = "<!doctype html><html><body></body></html>";
    config.single_instance_id = "com.mote.MoteFenestraWin";
    config.startup_args = args;
    config.crash_app_id = "mote";
    config.crash_app_version = MOTE_VERSION;
    config.accessibility.name = "Mote";
    config.accessibility.webview_name = "Mote 编辑器";

    // 关于页：只通过 AboutOptions 接入，不写自定义 AboutPage（与 Fenestra macOS 同模式）。
    // 手写 about_dialog 仅旧壳回退通道使用。
    config.about.app_version = MOTE_VERSION;
    config.about.build_number = std::to_string(MOTE_BUILD);
    // Windows 端无文件日志落盘：诊断路径留空，默认页隐藏该行（设计稿 §5 认可差异）。
    config.about.diagnostics_path.clear();
    config.about.brand.product_name = "Mote";
    config.about.brand.copyright = "© 2026 xiaotu · 小兔在线";
    config.about.update_status = [] { return CurrentAboutUpdateStatus(); };
    config.about.extensions.extra_fields = {
        {"版权", "© 2026 xiaotu · 小兔在线", ""},
        {"更新通道", "stable", ""},
        {"安装形态", mote::win::is_installed_copy() ? "安装版（静默升级）" : "绿色版（解压覆盖）", ""},
    };
    config.about.extensions.links = {
        {"官网与下载", "https://dl.xiaotu.online/mote/"},
    };
    config.about.extensions.actions = {
        {"mote.check_updates", "检查更新…", "",
         [] {
             if (g_app && g_app->activeShell())
                 mote::win::check_for_updates_now(g_app->activeShell()->hwnd());
         }},
    };

    auto runtime = std::make_unique<fns::kernel::Runtime>(
        std::move(config), fns::kernel::make_win32_platform());
    if (!runtime->initialize()) {
        return runtime->instance_state() == fns::kernel::InstanceState::Secondary ? 0 : 1;
    }

    mote::fwin::App app(*runtime);
    g_app = &app;
    // 路径一：动作只触发检查；检查结束后写回新状态并让框架重渲染关于页。
    mote::win::set_update_check_finished_hook(
        [&runtime] { runtime->about().set_update_status(CurrentAboutUpdateStatus()); });
    runtime->events().subscribe("menu.command",
        [&app](std::string_view id) { app.onMenuCommand(id); });
    runtime->events().subscribe("instance.forwarded",
        [&app](std::string_view payload) { app.onForwardedArgs(payload); });

    mote::fwin::Shell *shell = app.createFirstShell(first_path_arg(args));
    if (!shell)
        return 1;
    shell->show();
    app.startUpdater();
    mote::fwin::InstallKeyboardHook();

    mote::perfMark("fenestra_win:run");
    runtime->run();

    mote::win::set_update_check_finished_hook(nullptr);
    g_app = nullptr;
    mote::fwin::RemoveKeyboardHook();
    return 0;
}
