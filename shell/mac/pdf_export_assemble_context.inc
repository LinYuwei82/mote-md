// PDF 汇编的文档级共享状态。对象编号必须严格沿用原顺序：
// pages 根对象先占 1 号，随后逐页分配字体/内容/缩放/恢复/页对象。
struct PdfAssemblePatterns {
    const std::regex mediaBox{"/MediaBox\\s*\\[\\s*([-0-9.]+)\\s+([-0-9.]+)\\s+([-0-9.]+)\\s+([-0-9.]+)\\s*\\]"};
    const std::regex resources{"/Resources\\s+(\\d+)\\s+0\\s+R"};
    const std::regex contentArray{"/Contents\\s*\\[([^\\]]*)\\]"};
    const std::regex contentOne{"/Contents\\s+(\\d+)\\s+0\\s+R"};
    const std::regex ref{"(\\d+)\\s+0\\s+R"};
    const std::regex descriptorFile{"/(FontFile3|FontFile2|FontFile)\\s+(\\d+)\\s+0\\s+R"};
    const std::regex descriptorName{"/FontName\\s*/([A-Za-z0-9+._-]+)"};
    const std::regex skip{"/Type\\s*/(Pages|Catalog|Annot)\\b"};
};

const PdfAssemblePatterns &pdfAssemblePatterns()
{
    static const PdfAssemblePatterns patterns;
    return patterns;
}

struct PdfAssembleContext {
    PdfAssembleContext(PdfJob *job, const PdfAssemblePatterns &patterns)
        : job(job), patterns(patterns) {}

    PdfJob *job;
    const PdfAssemblePatterns &patterns;
    std::map<int, std::string> objects;
    int nextNum = 1;
    const int pagesNum = nextNum++;
    std::vector<int> pageRefs;
    std::vector<std::map<std::string, std::string>> groupFonts;
    std::map<std::pair<int, std::string>, int> groupFontObj;
};

int pdfFontGroupForPage(const PdfAssembleContext &assembly, const PdfPage &page)
{
    for (size_t g = 0; g < assembly.job->fontChunks.size(); ++g) {
        if (page.top >= assembly.job->fontChunks[g].first - 0.5
            && page.bottom <= assembly.job->fontChunks[g].second + 0.5)
            return static_cast<int>(g);
    }
    return -1;
}

void pdfCollectAssemblyFonts(PdfAssembleContext &assembly)
{
    for (NSData *data : assembly.job->fontPDFs) {
        std::map<std::string, std::string> fonts;
        pdfCollectFonts(data, fonts);
        assembly.groupFonts.push_back(fonts);
    }
}

std::map<int, std::string> pdfPageFontFiles(const PdfAssembleContext &assembly,
                                            const PdfChunkInfo &info)
{
    std::map<int, std::string> pageFontFiles;
    for (const auto &kv : info.bodies) {
        std::smatch fm;
        if (!std::regex_search(kv.second, fm, assembly.patterns.descriptorFile))
            continue;
        std::smatch nm;
        if (!std::regex_search(kv.second, nm, assembly.patterns.descriptorName))
            continue;
        std::string name = nm[1].str();
        const size_t plus = name.find('+');
        if (plus != std::string::npos)
            name = name.substr(plus + 1);
        pageFontFiles[atoi(fm[2].str().c_str())] = name;
    }
    return pageFontFiles;
}
