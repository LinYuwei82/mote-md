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
