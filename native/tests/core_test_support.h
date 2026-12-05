#pragma once

// core 无窗口测试的共享断言、宿主替身与临时目录工具。
// 断言计数使用 inline 变量，所有翻译单元汇总到同一份状态。

#include "core/editor_controller.h"
#include "core/json.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using mote::EditorController;
using mote::EditorHost;
using mote::JsonValue;
using mote::ViewState;

inline int gChecks = 0;
inline int gFailures = 0;

inline void reportFailure(const char *file, int line, const std::string &what)
{
    ++gFailures;
    std::fprintf(stderr, "FAIL %s:%d  %s\n", file, line, what.c_str());
}

#define CHECK(expr)                                                              \
    do {                                                                         \
        ++gChecks;                                                               \
        if (!(expr))                                                             \
            reportFailure(__FILE__, __LINE__, "断言失败：" #expr);                \
    } while (false)

template <typename A, typename B>
void checkEqual(const A &actual, const B &expected, const char *file, int line,
                const char *expression)
{
    ++gChecks;
    if (!(actual == expected)) {
        std::ostringstream message;
        message << expression << "\n  实际：" << actual << "\n  期望：" << expected;
        reportFailure(file, line, message.str());
    }
}

#define CHECK_EQ(actual, expected) checkEqual((actual), (expected), __FILE__, __LINE__, #actual)

class TestHost : public EditorHost
{
public:
    void evaluateJs(const std::string &script) override { scripts.push_back(script); }
    void loadPage(const std::string &baseDir) override { loadedDirs.push_back(baseDir); }

    void setClipboard(const std::string &text, const std::string &html) override
    {
        clipboardTextValue = text;
        clipboardHtmlValue = html;
    }
    std::string clipboardText() override { return clipboard; }
    bool clipboardImage(std::vector<std::uint8_t> *bytes, std::string *mime) override
    {
        if (imageBytes.empty())
            return false;
        *bytes = imageBytes;
        *mime = imageMime;
        return true;
    }
    void openExternal(const std::string &url) override { externalUrl = url; }
    void saveRequested(const std::string &text) override { savedText = text; }
    void openRequested() override { ++openCount; }
    void dropReceived(const std::string &name, const std::string &text) override
    {
        droppedName = name;
        droppedText = text;
    }
    void exportHtmlReady(const std::string &html) override { exportedHtml = html; }
    void exportPdfRequested(const std::string &path) override { pdfPaths.push_back(path); }
    void exportPdfFailed(const std::string &message) override { pdfFailure = message; }
    void fileDropRequested(const std::string &path) override { openedByDrop = path; }
    void statusMessage(const std::string &message) override { status = message; }
    void errorOccurred(const std::string &message) override { error = message; }
    void ready() override { ++readyCount; }
    void dirtyChanged(bool dirty) override { dirtyValues.push_back(dirty); }
    void viewStateChanged(const ViewState &state) override { view = state; }
    void statsChanged(int cjk, int words) override
    {
        statsCjk = cjk;
        statsWords = words;
    }
    void logMessage(const std::string &message) override { logs.push_back(message); }

    bool hasScript(const std::string &needle) const
    {
        for (const std::string &script : scripts) {
            if (script.find(needle) != std::string::npos)
                return true;
        }
        return false;
    }

    std::vector<std::string> scripts;
    std::vector<std::string> loadedDirs;
    std::vector<bool> dirtyValues;
    std::vector<std::string> pdfPaths;
    std::vector<std::string> logs;
    std::string clipboard;
    std::vector<std::uint8_t> imageBytes;
    std::string imageMime = "image/png";
    std::string clipboardTextValue;
    std::string clipboardHtmlValue;
    std::string externalUrl;
    std::string savedText;
    std::string droppedName;
    std::string droppedText;
    std::string exportedHtml;
    std::string pdfFailure;
    std::string openedByDrop;
    std::string status;
    std::string error;
    ViewState view;
    int statsCjk = -1;
    int statsWords = -1;
    int readyCount = 0;
    int openCount = 0;
};

inline std::string makeTempDir()
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path dir = fs::temp_directory_path() / ("mote-core-tests-" + std::to_string(stamp));
    std::error_code error;
    fs::create_directories(dir, error);
    return dir.string();
}

inline std::string readTestTextFile(const char *path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in.good())
        return {};
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
