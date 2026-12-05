static void testBlockLayout()
{
    using mote::BlockLayout;
    using mote::blockStartOffset;
    using mote::joinBlocks;
    using mote::measureBlockGaps;

    const std::vector<std::string> ab = { "A", "B" };

    // 默认排版（一块之间 2 个换行 + 文末 1 个）就是改动前的固定拼法
    BlockLayout standard;
    standard.between = { 2 };
    standard.trailing = 1;
    CHECK_EQ(joinBlocks(ab, standard), std::string("A\n\nB\n"));

    // 间隔 1/2/3/4 个换行：量出来的间隔要能逐字节拼回原文
    for (const int newlines : { 1, 2, 3, 4 }) {
        const std::string text = "A" + std::string(static_cast<size_t>(newlines), '\n') + "B";
        const mote::MeasuredLayout measured = measureBlockGaps(text, ab);
        CHECK(measured.ok);
        CHECK_EQ(measured.layout.between.size(), static_cast<size_t>(1));
        CHECK_EQ(measured.layout.between.at(0), newlines);
        CHECK_EQ(joinBlocks(ab, measured.layout), text);
    }

    // 文首、文末多余空行
    {
        const std::string text = "\n\nA\n\nB\n\n\n";
        const mote::MeasuredLayout measured = measureBlockGaps(text, ab);
        CHECK(measured.ok);
        CHECK_EQ(measured.layout.leading, 2);
        CHECK_EQ(measured.layout.between.at(0), 2);
        CHECK_EQ(measured.layout.trailing, 3);
        CHECK_EQ(joinBlocks(ab, measured.layout), text);
    }

    // 全空文档：没有块，换行全部算文末，不崩溃
    {
        const mote::MeasuredLayout measured = measureBlockGaps("\n\n\n", {});
        CHECK(measured.ok);
        CHECK_EQ(measured.layout.trailing, 3);
        CHECK_EQ(joinBlocks({}, measured.layout), std::string("\n\n\n"));
        CHECK(measureBlockGaps("", {}).ok);
    }

    // 空块与代码块混合：块内换行不参与间隔统计
    {
        const std::vector<std::string> blocks = { "# 标题", "```\nline1\n\nline2\n```", "" };
        const std::string text = "# 标题\n\n\n```\nline1\n\nline2\n```\n\n";
        const mote::MeasuredLayout measured = measureBlockGaps(text, blocks);
        CHECK(measured.ok);
        CHECK_EQ(measured.layout.between.at(0), 3);
        // 末尾空块不占字节，紧邻的换行归到文末；拼接结果不变才是硬约束
        CHECK_EQ(measured.layout.between.at(1), 0);
        CHECK_EQ(measured.layout.trailing, 2);
        CHECK_EQ(joinBlocks(blocks, measured.layout), text);
    }

    // 空块按零长度处理：间隔分布可能与原文不同，但拼接结果不变
    {
        const std::vector<std::string> blocks = { "A", "", "B" };
        const std::string text = "A\n\n\n\nB";
        const mote::MeasuredLayout measured = measureBlockGaps(text, blocks);
        CHECK(measured.ok);
        CHECK_EQ(joinBlocks(blocks, measured.layout), text);
    }

    // 块偏移：替代前端「每块固定 +2」的累加，指向每块起点
    {
        BlockLayout layout;
        layout.leading = 1;
        layout.between = { 2, 3 };
        layout.trailing = 0;
        const std::vector<std::string> blocks = { "A", "BB", "C" };
        const std::string text = joinBlocks(blocks, layout);
        CHECK_EQ(text, std::string("\nA\n\nBB\n\n\nC"));
        CHECK_EQ(blockStartOffset(blocks, layout, 0), static_cast<size_t>(1));
        CHECK_EQ(blockStartOffset(blocks, layout, 1), static_cast<size_t>(4));
        CHECK_EQ(blockStartOffset(blocks, layout, 2), static_cast<size_t>(9));
        for (std::size_t i = 0; i < blocks.size(); ++i)
            CHECK_EQ(text.compare(blockStartOffset(blocks, layout, i), blocks[i].size(), blocks[i]), 0);
        CHECK_EQ(blockStartOffset(blocks, layout, 3), std::string::npos);
    }

    // between 缺项或为负数时按 0 处理，不产生多余的换行
    {
        BlockLayout layout;
        layout.between = { -3 };
        CHECK_EQ(joinBlocks(ab, layout), std::string("AB"));
    }

    // 块文本对不上（顺序错、块外有非换行字符）时明确失败，调用方回退默认间隔
    CHECK(!measureBlockGaps("B\n\nA", ab).ok);
    CHECK(!measureBlockGaps("A x B", ab).ok);
    CHECK(!measureBlockGaps("A\n\nB 尾巴", ab).ok);
}


static void testPdfPending()
{
    TestHost host;
    EditorController controller(host);

    controller.requestExportPdf("");
    CHECK_EQ(host.pdfFailure, std::string("导出失败：没有指定保存位置"));

    // 页面未就绪：先记下，ready 后再导出
    controller.setMarkdown("x", "/tmp/a");
    controller.requestExportPdf("/tmp/out.pdf");
    CHECK(host.pdfPaths.empty());
    CHECK_EQ(controller.pendingPdfPath(), std::string("/tmp/out.pdf"));

    controller.handleMessage(R"({"type":"ready"})");
    CHECK_EQ(host.pdfPaths.size(), static_cast<size_t>(1));
    CHECK_EQ(host.pdfPaths.at(0), std::string("/tmp/out.pdf"));
    CHECK(controller.pendingPdfPath().empty());

    controller.requestExportPdf("/tmp/out2.pdf");
    CHECK_EQ(host.pdfPaths.size(), static_cast<size_t>(2));
}

static void testCommandTable()
{
    using mote::CommandId;
    using mote::CommandSpec;
    using mote::MenuSpec;

    const std::vector<MenuSpec> &menus = mote::menus();
    CHECK_EQ(menus.size(), static_cast<size_t>(4));
    CHECK_EQ(menus.at(0).title, std::string("文件"));
    CHECK_EQ(menus.at(1).title, std::string("编辑"));
    CHECK_EQ(menus.at(2).title, std::string("格式"));
    CHECK_EQ(menus.at(3).title, std::string("视图"));

    // 每个菜单项都能解析出规格，且同一命令只出现一次
    std::vector<CommandId> seen;
    std::set<std::string> shortcuts;
    for (const MenuSpec &menu : menus) {
        for (const CommandId id : menu.items) {
            if (id == CommandId::Separator)
                continue;
            const CommandSpec *spec = mote::findCommand(id);
            CHECK(spec != nullptr);
            if (!spec)
                continue;
            bool duplicated = false;
            for (const CommandId previous : seen) {
                if (previous == id)
                    duplicated = true;
            }
            CHECK(!duplicated);
            seen.push_back(id);

            CHECK(!spec->title.empty());
            for (const std::string &shortcut : spec->shortcuts) {
                // 快捷键全局唯一：新增命令时最容易在这里发现冲突
                CHECK(shortcuts.insert(shortcut).second);
            }
            if (spec->disabledInSource)
                CHECK(id == CommandId::ExportPdf);
        }
    }
    CHECK_EQ(seen.size(), static_cast<size_t>(34));

    // 格式项与前端 formatAction 的名称必须逐字一致
    const CommandSpec *inlineCode = mote::findCommand(CommandId::FormatInlineCode);
    CHECK(inlineCode && inlineCode->formatAction == "inlineCode");
    const CommandSpec *paragraph = mote::findCommand(CommandId::FormatParagraph);
    CHECK(paragraph && paragraph->formatAction == "paragraph" && paragraph->shortcuts.empty());
    const CommandSpec *hr = mote::findCommand(CommandId::FormatHr);
    CHECK(hr && hr->formatAction == "hr" && hr->shortcuts.empty());

    // 可勾选项与多快捷键
    const CommandSpec *toc = mote::findCommand(CommandId::ToggleToc);
    CHECK(toc && toc->checkable && toc->shortcuts.at(0) == "cmd+shift+l");
    const CommandSpec *source = mote::findCommand(CommandId::ToggleSource);
    CHECK(source && source->shortcuts.size() == 2 && source->shortcuts.at(1) == "cmd+/");
    const CommandSpec *zoomIn = mote::findCommand(CommandId::ZoomIn);
    CHECK(zoomIn && zoomIn->shortcuts.size() == 3);

    // 视图菜单顺序（目录 → 源码 → 分隔 → 深色 → 跟随 → 分隔 → 缩放三连）
    const std::vector<CommandId> &view = menus.at(3).items;
    CHECK_EQ(view.size(), static_cast<size_t>(9));
    CHECK(view.at(0) == CommandId::ToggleToc);
    CHECK(view.at(2) == CommandId::Separator);
    CHECK(view.at(8) == CommandId::ZoomReset);
}

static void testTextEncoding()
{
    // UTF-8 BOM 去掉，其余字节保持原样
    CHECK(mote::normalizeTextEncoding("\xEF\xBB\xBF你好") == "你好");
    CHECK(mote::isValidUtf8("你好"));

    // UTF-16 LE：BOM + 'A' + '你'
    const std::string le = std::string("\xFF\xFE", 2) + std::string("\x41\x00\x60\x4F", 4);
    CHECK(mote::normalizeTextEncoding(le) == "A你");
    // UTF-16 BE：BOM + 'A' + '你'
    const std::string be = std::string("\xFE\xFF", 2) + std::string("\x00\x41\x4F\x60", 4);
    CHECK(mote::normalizeTextEncoding(be) == "A你");

    // 代理对（U+1F600）正确合成为一个码点：4 字节 UTF-8
    const std::string emoji = std::string("\xFF\xFE", 2) + std::string("\x3D\xD8\0\xDE", 4);
    CHECK(mote::normalizeTextEncoding(emoji) == "\xF0\x9F\x98\x80");

    // GBK 的「中文」不是合法 UTF-8，原样返回，由调用方按系统代码页兜底
    const std::string gbk = "\xD6\xD0\xCE\xC4";
    CHECK(!mote::isValidUtf8(gbk));
    CHECK(mote::normalizeTextEncoding(gbk) == gbk);
}
