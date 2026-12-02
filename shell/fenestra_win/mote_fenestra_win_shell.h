#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/command_table.h"

namespace fns::kernel {
class Runtime;
class WebView;
class Window;
}

namespace mote {
class EditorController;
struct ViewState;
}

namespace mote::fwin {

class App;
class Host;

// 快捷键截获后回到窗口线程的私有消息（避开 Fenestra 托盘 WM_APP+1 与更新 WM_APP+8）。
constexpr UINT kShortcutMessage = WM_APP + 7;

// 保存前拦截的后续动作：与旧 Windows 壳的状态机一致。
enum class AfterSave {
    None,
    OpenDialog,
    OpenPath,
    NewDocument,
    CloseWindow,
    Quit,
    ExportPdf,
    DropText,
};

// Step 2 的 Fenestra Windows 外壳：窗口/菜单/对话框交给 Fenestra 的 Win32 后端，
// 文档与页面状态机仍然是 core 的 EditorController。旧 shell/win 原样保留。
class Shell {
public:
    Shell(App &app, std::size_t index, HWND hwnd, const std::string &pending_path);
    ~Shell();

    void show();
    void activate();
    void openPath(const std::string &path);
    bool isShowingPath(const std::string &path) const;
    bool visible() const { return visible_; }
    HWND hwnd() const { return hwnd_; }
    std::size_t index() const { return index_; }
    bool dirty() const;
    std::string displayName() const;
    void updateTitle();
    void resizeContent();
    void pageBecameReady();
    void applyViewState(const mote::ViewState &state);
    void performCommand(mote::CommandId command);
    void rebuildMenu();
    void handleTimer(UINT_PTR id);
    void handleSettingChange(WPARAM wparam, LPARAM lparam);
    void hideWindow();
    bool requestClose();
    bool confirmQuit();
    void finishClose();
    void runStartupCommand();
    void runOpen2();
    void runEvalProbe();
    void runDropProbe(const std::vector<std::string> &paths);

    // 键盘钩子：Ctrl+V 时剪贴板里是图片则由外壳粘贴（保留 alpha）。
    bool hasClipboardImage() const;
    bool pasteClipboardImageShortcut();
    bool sourceMode() const { return source_on_; }

private:
    friend class Host;
    friend class App;

    void evaluate(const std::string &script);
    void loadPageInternal(const std::string &base_dir);
    void injectMarkdown(const std::string &text);
    void onRawMessage(std::string_view text);
    void dropReceived(const std::string &name, const std::string &text);
    void fileDropRequested(const std::string &path);
    void onNativeDrop(const std::vector<std::string> &paths);
    void startBlank();
    void startNewDocument();
    void openDocument();
    void beginSave(bool save_as);
    void saveText(const std::string &text);
    bool writeText(const std::string &text, const std::string &path);
    void exportHtmlReady(const std::string &html);
    void exportPdfPrompt();
    void exportPdfRequested(const std::string &path);
    void showStatus(const std::string &text);
    void openExternal(const std::string &url);
    void applyTheme();
    bool systemIsDark() const;
    void prepareForReplace(AfterSave after, const std::string &path,
                           const std::string &text = {});    void runAfterSave();
    void resetAfterSave();
    bool clipboardImage(std::vector<std::uint8_t> *bytes, std::string *mime);

    App &app_;
    std::size_t index_ = 0;
    HWND hwnd_ = nullptr;
    fns::kernel::Runtime *runtime_ = nullptr;
    fns::kernel::Window *window_ = nullptr;
    fns::kernel::WebView *webview_ = nullptr;
    std::unique_ptr<Host> host_;
    std::unique_ptr<mote::EditorController> controller_;

    std::string file_path_;
    std::string last_dir_;
    std::string last_text_;
    std::string pending_status_;
    bool crlf_ = false;
    bool blank_load_ = false;
    bool save_as_requested_ = false;
    bool toc_on_ = false;
    bool source_on_ = false;
    bool follow_system_ = true;
    bool dark_mode_ = false;
    double last_zoom_ = 1.0;
    bool visible_ = false;
    bool drop_registered_ = false;
    AfterSave after_save_ = AfterSave::None;
    std::string after_save_path_;
    std::string after_save_text_;
    std::vector<std::string> drop_probe_paths_;
};

// 应用级路由：新窗口、最近文件与外部打开请求统一分配到窗口实例。
class App {
public:
    explicit App(fns::kernel::Runtime &runtime);
    ~App();

    fns::kernel::Runtime &runtime() { return runtime_; }

    Shell *createFirstShell(const std::string &pending_path);
    Shell *createWindow(const std::string &pending_path);
    void openRequestedPath(const std::string &path);
    void onMenuCommand(std::string_view id);
    void onForwardedArgs(std::string_view json);

    Shell *activeShell();
    Shell *shellForWindow(HWND hwnd);
    void setActive(Shell *shell);
    void onShellHidden(Shell *shell);
    void requestQuit(Shell *skip);
    std::size_t visibleShellCount() const;

    void startUpdater();
    bool handleUpdaterMessage(HWND hwnd, LPARAM lparam);

private:
    Shell *createShellForIndex(std::size_t index, const std::string &pending_path);
    HWND findUnclaimedWindow();

    fns::kernel::Runtime &runtime_;
    std::vector<std::unique_ptr<Shell>> shells_;
    std::unordered_map<HWND, Shell *> by_window_;
    Shell *active_ = nullptr;
    HWND updater_hwnd_ = nullptr;
    bool quitting_ = false;
};

// 进程级低级键盘钩子：Chromium 会先吃掉部分组合键（Ctrl+Shift+S 等），
// 在它之前按 core 命令表截获；首窗安装、进程退出时卸载。
void InstallKeyboardHook();
void RemoveKeyboardHook();

} // namespace mote::fwin
