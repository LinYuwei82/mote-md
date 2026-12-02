#include "mote_fenestra_win_shell.h"

#include "core/perf.h"
#include "fns/kernel/platform.h"
#include "fns/kernel/runtime.h"
#include "fns/kernel/single_instance.h"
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

    auto runtime = std::make_unique<fns::kernel::Runtime>(
        std::move(config), fns::kernel::make_win32_platform());
    if (!runtime->initialize()) {
        return runtime->instance_state() == fns::kernel::InstanceState::Secondary ? 0 : 1;
    }

    mote::fwin::App app(*runtime);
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

    mote::fwin::RemoveKeyboardHook();
    return 0;
}
