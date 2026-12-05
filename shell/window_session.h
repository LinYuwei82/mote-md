#pragma once

#include <string>
#include <utility>

namespace mote::shell {

// 与具体窗口工具包无关的文档会话数据。文件读写、保存确认仍由窗口外壳负责，
// 这里只保存当前文档及下一次保存所需的信息，避免窗口类退化成状态杂货铺。
struct DocumentSession {
    std::string path;
    std::string directory;
    std::string last_text;
    bool crlf = false;
    bool blank_load = false;
    bool save_as_requested = false;
};

// 菜单、页面状态和主题共享的纯数据。ViewState 仍由 core 维护协议语义，
// 这份快照只供原生菜单和窗口外观使用。
struct ViewPreferences {
    bool toc = false;
    bool source = false;
    bool follow_system = true;
    bool dark = false;
    double last_zoom = 1.0;
};

// “先保存当前文档，再执行后续动作”的参数包。Action 由各平台自己的枚举定义，
// 因为关闭、退出、拖放等动作在不同壳里并不完全相同。
template <typename Action>
struct SaveContinuation {
    Action action{};
    std::string path;
    std::string text;

    void set(Action next, std::string next_path = {}, std::string next_text = {})
    {
        action = next;
        path = std::move(next_path);
        text = std::move(next_text);
    }

    void reset()
    {
        action = Action{};
        path.clear();
        text.clear();
    }
};

} // namespace mote::shell
