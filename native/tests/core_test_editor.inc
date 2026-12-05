static void testBase64()
{
    const std::vector<std::uint8_t> hello = mote::base64Decode("aGVsbG8=");
    CHECK_EQ(std::string(hello.begin(), hello.end()), std::string("hello"));

    // 页面可能带换行；解码时忽略空白
    const std::vector<std::uint8_t> wrapped = mote::base64Decode("aGVs\nbG8=");
    CHECK_EQ(std::string(wrapped.begin(), wrapped.end()), std::string("hello"));
    CHECK(mote::base64Decode("").empty());
}

static void testPaths()
{
    CHECK(mote::isMarkdownPath("/tmp/a.MD"));
    CHECK(mote::isMarkdownPath("a.txt"));
    CHECK(mote::isMarkdownPath("a.markdown"));
    CHECK(!mote::isMarkdownPath("a.pdf"));
    CHECK(mote::isImagePath("a.JPEG"));
    CHECK(mote::isImagePath("a.heic"));
    CHECK(!mote::isImagePath("a.svg"));

    CHECK_EQ(mote::fileNameOf("/x/y/a.md"), std::string("a.md"));
    CHECK_EQ(mote::extensionOf("a.tar.gz"), std::string("gz"));
    CHECK_EQ(mote::stemOf("a.tar.gz"), std::string("a.tar"));
    CHECK_EQ(mote::extensionOf(".gitignore"), std::string());
    CHECK_EQ(mote::fileNameOf("C:\\docs\\a.md"), std::string("a.md"));

    CHECK_EQ(mote::fileUrlForDirectory("/tmp/a b/"), std::string("file:///tmp/a%20b/"));
    CHECK_EQ(mote::fileUrlForDirectory("/tmp/doc"), std::string("file:///tmp/doc/"));
    CHECK_EQ(mote::fileUrlForDirectory("C:\\docs"), std::string("file:///C:/docs/"));
}

static void testImageStore()
{
    const std::string dir = makeTempDir();

    const mote::StoredImage first =
        mote::storeImage(dir, {1, 2, 3}, "image/png", "photo.jpeg", false);
    CHECK(first.ok);
    CHECK_EQ(first.relativePath, std::string("assets/photo.jpg"));
    CHECK(fs::exists(fs::path(dir) / first.relativePath));

    // 重名不覆盖：第二张退化成 -2
    const mote::StoredImage second =
        mote::storeImage(dir, {4}, "image/png", "photo.jpeg", false);
    CHECK(second.ok);
    CHECK_EQ(second.relativePath, std::string("assets/photo-2.jpg"));

    // 粘贴命名走固定时间戳（真实运行取当前时间）
    const mote::StoredImage paste =
        mote::storeImage(dir, {5}, "", "", true, "20260101-120000");
    CHECK(paste.ok);
    CHECK_EQ(paste.relativePath, std::string("assets/paste-20260101-120000.png"));

    // 写进去的字节与源一致
    std::ifstream in(fs::path(dir) / first.relativePath, std::ios::binary);
    const std::vector<std::uint8_t> readBack((std::istreambuf_iterator<char>(in)),
                                            std::istreambuf_iterator<char>());
    CHECK(readBack == std::vector<std::uint8_t>({1, 2, 3}));

    // 未命名文档：明确报错，不写任何位置
    const mote::StoredImage noDir = mote::storeImage("", {1}, "image/png", "x.png", false);
    CHECK(!noDir.ok);
    CHECK(noDir.error.find("请先保存") != std::string::npos);

    CHECK_EQ(mote::sanitizedBase("a b?.png"), std::string("a-b-"));
    CHECK_EQ(mote::sanitizedBase("..."), std::string("image"));
    CHECK_EQ(mote::imageExtension("image/jpeg", ""), std::string("jpg"));
    CHECK_EQ(mote::imageExtension("", "a.PNG"), std::string("png"));

    std::error_code error;
    fs::remove_all(dir, error);
}

static void testPendingMarkdown()
{
    TestHost host;
    EditorController controller(host);

    controller.setMarkdown("# hi", "/tmp/mote-doc");
    CHECK_EQ(host.loadedDirs.size(), static_cast<size_t>(1));
    CHECK_EQ(host.loadedDirs.at(0), std::string("/tmp/mote-doc"));
    CHECK_EQ(controller.pageGeneration(), static_cast<std::uint64_t>(1));
    CHECK(host.scripts.empty()); // ready 之前不注入正文

    controller.handleMessage(R"({"type":"ready"})");
    CHECK(controller.pageReady());
    CHECK_EQ(host.readyCount, 1);
    CHECK_EQ(host.scripts.size(), static_cast<size_t>(3));
    CHECK(host.scripts.at(0).find("createElement('base')") != std::string::npos);
    CHECK(host.scripts.at(1).find(R"(setMarkdown("# hi"))") != std::string::npos);
    CHECK(host.scripts.at(2).find(R"(setTheme("light"))") != std::string::npos);

    // 同一目录下再 push：立即注入，不重载页面
    host.scripts.clear();
    controller.setMarkdown("# hi 2", "/tmp/mote-doc");
    CHECK_EQ(host.loadedDirs.size(), static_cast<size_t>(1));
    CHECK_EQ(host.scripts.size(), static_cast<size_t>(1));
    CHECK(host.scripts.at(0).find(R"(setMarkdown("# hi 2"))") != std::string::npos);

    // 未命名文档：清 <base>，再让页面清空，不重载
    host.scripts.clear();
    controller.newDocument();
    CHECK(controller.baseDir().empty());
    CHECK_EQ(host.loadedDirs.size(), static_cast<size_t>(1));
    CHECK_EQ(host.scripts.size(), static_cast<size_t>(2));
    CHECK(host.scripts.at(0).find("removeChild") != std::string::npos);
    CHECK(host.scripts.at(1).find("newDocument()") != std::string::npos);
}

static void testChangeBaseDirReloads()
{
    TestHost host;
    EditorController controller(host);
    controller.setMarkdown("old", "/tmp/a");
    controller.handleMessage(R"({"type":"ready"})");
    controller.notifySaved("saved body");

    host.scripts.clear();
    controller.setBaseDir("/tmp/b");
    CHECK_EQ(controller.pageGeneration(), static_cast<std::uint64_t>(2));
    CHECK_EQ(host.loadedDirs.size(), static_cast<size_t>(2));
    CHECK_EQ(host.loadedDirs.at(1), std::string("/tmp/b"));

    // 换目录后页面重载：正文用最近一次保存的内容恢复
    controller.handleMessage(R"({"type":"ready"})");
    CHECK(host.hasScript(R"(setMarkdown("saved body"))"));
}

static void testMessageDispatch()
{
    TestHost host;
    EditorController controller(host);

    controller.handleMessage(R"({"type":"dirty","value":true})");
    CHECK(controller.dirty());
    CHECK_EQ(host.dirtyValues.size(), static_cast<size_t>(1));
    CHECK(host.dirtyValues.at(0));

    controller.handleMessage(R"({"type":"stats","cjk":12,"words":30})");
    CHECK_EQ(host.statsCjk, 12);
    CHECK_EQ(host.statsWords, 30);

    controller.handleMessage(R"({"type":"save","text":"body"})");
    CHECK_EQ(host.savedText, std::string("body"));

    controller.handleMessage(R"({"type":"clipboardWrite","text":"t","html":"<b>t</b>"})");
    CHECK_EQ(host.clipboardTextValue, std::string("t"));
    CHECK_EQ(host.clipboardHtmlValue, std::string("<b>t</b>"));

    controller.handleMessage(R"({"type":"openLink","href":"https://example.com"})");
    CHECK_EQ(host.externalUrl, std::string("https://example.com"));

    controller.handleMessage(R"({"type":"open"})");
    CHECK_EQ(host.openCount, 1);

    controller.handleMessage(R"({"type":"drop","name":"a.md","text":"# a"})");
    CHECK_EQ(host.droppedName, std::string("a.md"));
    CHECK_EQ(host.droppedText, std::string("# a"));

    controller.handleMessage(R"({"type":"status","message":"提示"})");
    CHECK_EQ(host.status, std::string("提示"));

    controller.handleMessage(R"({"type":"error","message":"出错"})");
    CHECK_EQ(host.error, std::string("出错"));

    controller.handleMessage(R"({"type":"log","message":"jslog"})");
    CHECK_EQ(host.logs.size(), static_cast<size_t>(1));

    controller.handleMessage(R"({"type":"view","toc":true,"source":false,"zoom":1.5})");
    CHECK(host.view.toc);
    CHECK(!host.view.source);
    CHECK_EQ(host.view.zoom, 1.5);

    controller.handleMessage(R"({"type":"export","html":"<html>x</html>"})");
    CHECK_EQ(host.exportedHtml, std::string("<html>x</html>"));

    // 坏消息不应产生任何回调
    const size_t scriptsBefore = host.scripts.size();
    controller.handleMessage("not json");
    controller.handleMessage(R"({"type":"unknown"})");
    CHECK_EQ(host.scripts.size(), scriptsBefore);
}

static void testDirtyTracking()
{
    TestHost host;
    EditorController controller(host);

    controller.handleMessage(R"({"type":"dirty","value":true})");
    CHECK(controller.dirty());

    controller.notifySaved("abc");
    CHECK(!controller.dirty());
    CHECK_EQ(controller.lastSavedText(), std::string("abc"));
    CHECK_EQ(host.dirtyValues.back(), false);
    CHECK(host.hasScript(R"(markSaved("abc"))"));

    // 撤销回保存点：页面回报 false，状态保持一致
    controller.handleMessage(R"({"type":"dirty","value":false})");
    CHECK(!controller.dirty());

    // 打开/换文档后立即回到「未修改」
    controller.handleMessage(R"({"type":"dirty","value":true})");
    CHECK(controller.dirty());
    controller.setMarkdown("new doc", "/tmp/other");
    CHECK(!controller.dirty());
    CHECK_EQ(host.dirtyValues.back(), false);
}

static void testClipboardCommands()
{
    TestHost host;
    EditorController controller(host);

    host.clipboard = "hello";
    controller.clipboardCommand("paste");
    CHECK(host.hasScript(R"(clipboardPaste("hello"))"));

    host.clipboard.clear();
    controller.clipboardCommand("paste");
    CHECK_EQ(host.status, std::string("剪贴板里没有可粘贴的文本"));

    controller.clipboardCommand("cut");
    CHECK(host.scripts.back().find("clipboardCopy(true)") != std::string::npos);
    controller.clipboardCommand("copy");
    CHECK(host.scripts.back().find("clipboardCopy(false)") != std::string::npos);
}

static void testImageMessages()
{
    const std::string dir = makeTempDir();
    TestHost host;
    EditorController controller(host);
    controller.setMarkdown("", dir);
    controller.handleMessage(R"({"type":"ready"})");
    host.scripts.clear();

    // AQID = 0x01 0x02 0x03
    controller.handleMessage(
        R"({"type":"image","data":"AQID","mime":"image/png","source":"paste"})");
    CHECK(host.hasScript("insertImage(\"assets/paste-"));
    CHECK(host.status.find("已保存图片：assets/paste-") != std::string::npos);

    controller.handleMessage(R"({"type":"image","data":"","mime":"image/png"})");
    CHECK_EQ(host.status, std::string("图片未插入：剪贴板内容为空"));

    // 原生拖入图片：读文件 → 落盘 → 插入
    const fs::path imagePath = fs::path(dir) / "dropped.png";
    {
        std::ofstream out(imagePath, std::ios::binary);
        out.write("\x89PNG", 4);
    }
    CHECK(controller.acceptsNativeFileDrop({imagePath.string()}));
    CHECK(controller.handleNativeFileDrop({imagePath.string()}));
    CHECK(fs::exists(fs::path(dir) / "assets" / "dropped.png"));
    CHECK(host.hasScript("insertImage(\"assets/dropped.png\")"));

    // 原生拖入 .md：交给外壳打开
    CHECK(controller.handleNativeFileDrop({"/tmp/notes.md"}));
    CHECK(host.openedByDrop.find("notes.md") != std::string::npos);
    CHECK(!controller.acceptsNativeFileDrop({"/tmp/a.pdf"}));

    std::error_code error;
    fs::remove_all(dir, error);
}

static void testInjectDocumentHook()
{
    // 平台可以接管正文注入（Windows 大文档走分片）；默认实现仍是一条脚本
    class InjectCaptureHost : public TestHost
    {
    public:
        void injectDocument(const std::string &text) override { injected.push_back(text); }
        std::vector<std::string> injected;
    };

    InjectCaptureHost host;
    EditorController controller(host);
    controller.setMarkdown("大文档正文", "/tmp/hook");
    controller.handleMessage(R"({"type":"ready"})");
    CHECK_EQ(host.injected.size(), static_cast<size_t>(1));
    CHECK_EQ(host.injected.at(0), std::string("大文档正文"));
    CHECK(!host.hasScript("setMarkdown("));
}

static void testClipboardImagePaste()
{
    const std::string dir = makeTempDir();
    TestHost host;
    EditorController controller(host);
    controller.setMarkdown("", dir);
    controller.handleMessage(R"({"type":"ready"})");
    host.scripts.clear();

    host.imageBytes = {0x89, 'P', 'N', 'G', 0x1A};
    host.clipboard = "不应被使用";
    controller.clipboardCommand("paste");
    CHECK(host.hasScript("insertImage(\"assets/paste-"));
    CHECK(!host.hasScript("clipboardPaste"));
    CHECK(host.status.find("已保存图片：assets/paste-") != std::string::npos);

    bool has_png = false;
    std::error_code error;
    for (const auto &entry : fs::directory_iterator(fs::path(dir) / "assets", error)) {
        if (entry.path().extension() == ".png")
            has_png = true;
    }
    CHECK(has_png);
    fs::remove_all(dir, error);
}

static void testChunkSplitting()
{
    using mote::splitUtf8ByBudget;

    CHECK(splitUtf8ByBudget("", 16).empty());
    CHECK(splitUtf8ByBudget("abc", 0).empty());

    // 预算按 JSON 转义后的长度算：引号占 2 字节，所以 a 与引号不能同片
    const std::vector<std::string> quoted = splitUtf8ByBudget("a\"b", 2);
    CHECK_EQ(quoted.size(), static_cast<size_t>(3));
    CHECK_EQ(quoted.at(0), std::string("a"));
    CHECK_EQ(quoted.at(1), std::string("\""));
    CHECK_EQ(quoted.at(2), std::string("b"));

    // 中文每字符 3 字节，不能拆成半个字符
    const std::vector<std::string> chinese = splitUtf8ByBudget("中文", 4);
    CHECK_EQ(chinese.size(), static_cast<size_t>(2));
    CHECK_EQ(chinese.at(0), std::string("中"));
    CHECK_EQ(chinese.at(1), std::string("文"));

    // 单个 emoji 超过预算时独占一片，且不截断
    const std::vector<std::string> emoji = splitUtf8ByBudget("😀", 3);
    CHECK_EQ(emoji.size(), static_cast<size_t>(1));
    CHECK_EQ(emoji.at(0), std::string("😀"));

    // 任意预算下拼回去必须与原文一致
    const std::string mixed = "a\"b\\c\n中文😀xyz";
    for (const std::size_t budget : { 1, 2, 4, 8, 64 }) {
        std::string joined;
        for (const std::string &chunk : splitUtf8ByBudget(mixed, budget))
            joined += chunk;
        CHECK_EQ(joined, mixed);
    }

    // 1MB 级文本（注入分片通道的真实规模）：片数符合预算、拼回逐字节一致
    std::string big;
    while (big.size() < 1024 * 1024)
        big += "段落内容\"含引号与\\反斜杠\" 中文😀\ttab\n";
    std::string joinedBig;
    std::size_t pieces = 0;
    for (const std::string &chunk : splitUtf8ByBudget(big, 512 * 1024)) {
        CHECK(chunk.size() <= 512 * 1024);
        joinedBig += chunk;
        ++pieces;
    }
    CHECK(pieces >= 3);
    CHECK_EQ(joinedBig, big);
}
