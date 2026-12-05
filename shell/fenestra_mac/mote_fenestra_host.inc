namespace {

// EditorHost → Fenestra Runtime 的适配层。只做「执行脚本 / 换页 / 系统能力」转发，
// 文档状态机与消息语义全部留在 core。
class FenestraHost final : public mote::EditorHost
{
public:
    FenestraHost(MoteFenestraShell *owner, fns::kernel::Runtime *runtime,
                 std::size_t windowIndex)
        : m_owner(owner), m_runtime(runtime), m_windowIndex(windowIndex) {}

    void evaluateJs(const std::string &script) override
    {
        [m_owner evaluateScript:script];
    }
    void loadPage(const std::string &baseDir) override
    {
        [m_owner loadPageInDirectory:baseDir];
    }
    void setClipboard(const std::string &text, const std::string &html) override
    {
        if (!html.empty()) {
            m_runtime->set_clipboard_html(html, text);
            return;
        }
        m_runtime->set_clipboard_text(text);
    }
    std::string clipboardText() override
    {
        const auto text = m_runtime->clipboard_text();
        return text ? *text : std::string();
    }
    bool clipboardImage(std::vector<std::uint8_t> *bytes, std::string *mime) override
    {
        const auto png = m_runtime->clipboard_image_png();
        if (!png || png->empty())
            return false;
        bytes->assign(png->begin(), png->end());
        if (mime)
            *mime = "image/png";
        return true;
    }
    void openExternal(const std::string &url) override { [m_owner openExternalUrl:url]; }
    void saveRequested(const std::string &text) override { [m_owner saveText:text]; }
    void openRequested() override { [m_owner openDocument]; }
    void dropReceived(const std::string &name, const std::string &text) override
    {
        [m_owner acceptDroppedName:name text:text];
    }
    void exportHtmlReady(const std::string &html) override { [m_owner htmlExportReady:html]; }
    void exportPdfRequested(const std::string &path) override
    {
        [m_owner requestPdfExport:path];
    }
    void exportPdfFailed(const std::string &message) override
    {
        [m_owner showStatus:[NSString stringWithUTF8String:message.c_str()]];
    }
    void fileDropRequested(const std::string &path) override { [m_owner openPathFromDrop:path]; }
    void statusMessage(const std::string &message) override
    {
        [m_owner showStatus:[NSString stringWithUTF8String:message.c_str()]];
    }
    void errorOccurred(const std::string &message) override
    {
        NSString *plain = [NSString stringWithUTF8String:message.c_str()];
        [m_owner showStatus:[NSString stringWithFormat:@"前端错误：%@", plain ?: @""]];
    }
    void ready() override { [m_owner pageBecameReady]; }
    void dirtyChanged(bool dirty) override
    {
        // dirty 判定仍由 EditorController 负责；这里只把结果推给框架，
        // 退出拦截由框架统一完成「找脏窗口 / 激活 / 确认 / force 重入」。
        m_runtime->set_window_dirty(m_windowIndex, dirty);
        [m_owner updateWindowTitle];
    }
    void viewStateChanged(const mote::ViewState &state) override
    {
        [m_owner applyViewState:state];
    }
    void statsChanged(int cjk, int words) override
    {
        if (KeyLogEnabled())
            std::fprintf(stderr, "NATIVE stats cjk=%d words=%d\n", cjk, words);
    }
    void logMessage(const std::string &message) override
    {
        if (KeyLogEnabled() || mote::perfEnabled())
            std::fprintf(stderr, "JSLOG %s\n", message.c_str());
    }

private:
    __unsafe_unretained MoteFenestraShell *m_owner;
    fns::kernel::Runtime *m_runtime;
    std::size_t m_windowIndex;
};

} // namespace
