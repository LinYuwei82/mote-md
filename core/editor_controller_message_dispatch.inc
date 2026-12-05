namespace {

// handleMessage 的无状态消息域分派。需要访问控制器私有状态的 ready/image
// 仍留在主函数；这里只接收消息处理所需的小上下文，避免长参数列表。
struct EditorMessageContext {
    EditorController &controller;
    EditorHost &host;
    bool &dirty;
    bool &crossSelection;
};

bool handleViewMessage(const std::string &type, const JsonValue &message,
                       EditorMessageContext &context)
{
    if (type != "view")
        return false;
    ViewState state;
    state.toc = message.boolAt("toc");
    state.source = message.boolAt("source");
    state.zoom = message.numberAt("zoom", 1.0);
    context.host.viewStateChanged(state);
    return true;
}

bool handleDocumentMessage(const std::string &type, const JsonValue &message,
                           EditorMessageContext &context)
{
    if (type == "dirty") {
        context.dirty = message.boolAt("value");
        context.host.dirtyChanged(context.dirty);
        return true;
    }
    if (type == "stats") {
        context.host.statsChanged(static_cast<int>(message.numberAt("cjk")),
                                  static_cast<int>(message.numberAt("words")));
        return true;
    }
    if (type == "save") {
        context.host.saveRequested(message.stringAt("text"));
        return true;
    }
    if (type == "open") {
        context.host.openRequested();
        return true;
    }
    if (type == "drop") {
        context.host.dropReceived(message.stringAt("name"), message.stringAt("text"));
        return true;
    }
    return false;
}

bool handleEditMessage(const std::string &type, const JsonValue &message,
                       EditorMessageContext &context)
{
    if (type == "crossSelection") {
        // 页面自建跨块选区（原型）：只影响菜单复制/剪切的路由，不改正文
        context.crossSelection = message.boolAt("active");
        return true;
    }
    if (type == "editCommand") {
        // 页面（右键菜单）把编辑命令交回宿主，与编辑菜单、快捷键同一条路径
        context.controller.clipboardCommand(message.stringAt("command"));
        return true;
    }
    if (type == "clipboardWrite") {
        // 页面算好的内容落到系统剪贴板（复制/剪切共用这一条回路）。
        // html 是可选字段：不带就只写纯文本。
        context.host.setClipboard(message.stringAt("text"), message.stringAt("html"));
        return true;
    }
    if (type == "openLink") {
        context.host.openExternal(message.stringAt("href"));
        return true;
    }
    return false;
}

bool handleOutputMessage(const std::string &type, const JsonValue &message,
                         EditorMessageContext &context)
{
    if (type == "export") {
        context.host.exportHtmlReady(message.stringAt("html"));
        return true;
    }
    if (type == "status") {
        context.host.statusMessage(message.stringAt("message"));
        return true;
    }
    if (type == "error") {
        context.host.errorOccurred(message.stringAt("message"));
        return true;
    }
    if (type == "log") {
        context.host.logMessage(message.stringAt("message"));
        return true;
    }
    return false;
}

} // namespace
