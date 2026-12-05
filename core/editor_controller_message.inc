#include "editor_controller_message_dispatch.inc"

void EditorController::handleMessage(std::string_view json)
{
    JsonValue message;
    if (!parseJson(json, message) || !message.isObject())
        return;
    const std::string type = message.stringAt("type");

    if (type == "ready") {
        perfMark("core:ready_msg");
        m_pageReady = true;
        // 先把 <base> 与待注入正文推到当前页，再对外发 ready：
        // 顺序反了会让正文里的相对图片按旧目录解析。
        applyBaseHref();
        if (m_hasPending)
            injectMarkdown(m_pendingText);
        applyTheme();
        m_host.ready();
        // 另存为后立刻导出：页面刚重载完，等图片与字体稳定由平台负责
        if (!m_pendingPdfPath.empty()) {
            const std::string pending = m_pendingPdfPath;
            m_pendingPdfPath.clear();
            m_host.exportPdfRequested(pending);
        }
        return;
    }
    if (type == "image") {
        const std::vector<std::uint8_t> data = base64Decode(message.stringAt("data"));
        if (data.empty()) {
            m_host.statusMessage("图片未插入：剪贴板内容为空");
            return;
        }
        const std::string source = message.stringAt("source");
        saveImageBytes(data, message.stringAt("mime"), message.stringAt("name"),
                       source != "drop");
        return;
    }

    EditorMessageContext context{*this, m_host, m_dirty, m_crossSelection};
    if (handleViewMessage(type, message, context)
        || handleDocumentMessage(type, message, context)
        || handleEditMessage(type, message, context)
        || handleOutputMessage(type, message, context))
        return;
}

