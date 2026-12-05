struct PdfPageSource {
    double width = 0;
    double height = 0;
    int resources = 0;
    std::vector<int> contents;
};

bool pdfReadPageSource(const PdfAssembleContext &assembly, const std::string &pageBody,
                       PdfPageSource &source)
{
    std::smatch match;
    if (std::regex_search(pageBody, match, assembly.patterns.mediaBox)) {
        source.width = atof(match[3].str().c_str()) - atof(match[1].str().c_str());
        source.height = atof(match[4].str().c_str()) - atof(match[2].str().c_str());
    }
    if (source.width <= 0 || source.height <= 0)
        return false;
    if (std::regex_search(pageBody, match, assembly.patterns.resources))
        source.resources = atoi(match[1].str().c_str());
    if (std::regex_search(pageBody, match, assembly.patterns.contentArray)) {
        const std::string array = match[1].str();
        for (auto it = std::sregex_iterator(array.begin(), array.end(), assembly.patterns.ref);
             it != std::sregex_iterator(); ++it)
            source.contents.push_back(atoi((*it)[1].str().c_str()));
    } else if (std::regex_search(pageBody, match, assembly.patterns.contentOne)) {
        source.contents.push_back(atoi(match[1].str().c_str()));
    }
    return !source.contents.empty() && source.resources != 0;
}

void pdfRemapPageObjects(PdfAssembleContext &assembly, const PdfChunkInfo &info,
                         int group, const std::map<int, std::string> &pageFontFiles,
                         std::map<int, int> &remap, std::set<int> &redirected)
{
    const std::map<std::string, std::string> *fonts =
        group >= 0 && static_cast<size_t>(group) < assembly.groupFonts.size()
            ? &assembly.groupFonts[static_cast<size_t>(group)]
            : nullptr;
    for (const auto &kv : info.bodies) {
        const int oldNum = kv.first;
        const auto file = pageFontFiles.find(oldNum);
        if (file != pageFontFiles.end() && fonts) {
            const auto fit = fonts->find(file->second);
            if (fit != fonts->end()) {
                const auto key = std::make_pair(group, file->second);
                auto shared = assembly.groupFontObj.find(key);
                if (shared == assembly.groupFontObj.end()) {
                    const int num = assembly.nextNum++;
                    assembly.objects[num] = fit->second;
                    shared = assembly.groupFontObj.emplace(key, num).first;
                }
                remap[oldNum] = shared->second;
                redirected.insert(oldNum);
                continue;
            }
        }
        remap[oldNum] = assembly.nextNum++;
    }
}

void pdfWritePageObjects(PdfAssembleContext &assembly, const PdfChunkInfo &info,
                         const std::map<int, int> &remap, const std::set<int> &redirected)
{
    for (const auto &kv : info.bodies) {
        if (redirected.count(kv.first))
            continue;
        const std::string &body = kv.second;
        const int newNum = remap.at(kv.first);
        const bool skip = kv.first == info.pageNum
            || std::regex_search(body, assembly.patterns.skip);
        if (skip) {
            assembly.objects[newNum] = "null";
            continue;
        }
        const size_t streamPos = body.find("stream");
        if (streamPos == std::string::npos)
            assembly.objects[newNum] = pdfRewriteRefs(body, remap);
        else
            assembly.objects[newNum] = pdfRewriteRefs(body.substr(0, streamPos), remap)
                + body.substr(streamPos);
    }
}

void pdfWritePlacedPage(PdfAssembleContext &assembly, const PdfPage &page,
                        const PdfPageSource &source, std::map<int, int> &remap)
{
    const double scale = page.scale;
    // createPDF 的页盒可能比请求的分段高度略高（有取整余量），
    // 多出的空白在盒底部、正文贴着盒顶；先把它抬回，再按内容区顶部对齐。
    const double bandH = page.bottom - page.top;
    const double lift = source.height - bandH;
    const double outH = bandH * scale;
    const double ty = kPdfMarginBottom + kPdfContentH - outH;
    const std::string prefix = "q " + pdfFmt(scale) + " 0 0 " + pdfFmt(scale) + " "
        + pdfFmt(kPdfMarginLeft) + " " + pdfFmt(ty) + " cm\n"
        + "1 0 0 1 0 " + pdfFmt(-lift) + " cm\n";
    const int scaleNum = assembly.nextNum++;
    const int restoreNum = assembly.nextNum++;
    assembly.objects[scaleNum] = "<< /Length " + std::to_string(prefix.size())
        + " >>\nstream\n" + prefix + "endstream";
    assembly.objects[restoreNum] = "<< /Length 2 >>\nstream\nQ\nendstream";

    std::string contents = "[ " + std::to_string(scaleNum) + " 0 R";
    for (int content : source.contents)
        contents += " " + std::to_string(remap[content]) + " 0 R";
    contents += " " + std::to_string(restoreNum) + " 0 R ]";
    const std::string body = "<< /Type /Page /Parent " + std::to_string(assembly.pagesNum)
        + " 0 R /MediaBox [0 0 " + pdfFmt(kPdfPageW) + " " + pdfFmt(kPdfPageH)
        + "] /Resources " + std::to_string(remap[source.resources])
        + " 0 R /Contents " + contents + " >>";
    const int pageNum = assembly.nextNum++;
    assembly.objects[pageNum] = body;
    assembly.pageRefs.push_back(pageNum);
}

bool pdfAssemblePage(PdfAssembleContext &assembly, size_t pageIndex)
{
    PdfChunkInfo info;
    if (!pdfParseChunk(assembly.job->pagePDFs[pageIndex], info))
        return false;
    const std::string &pageBody = info.bodies[info.pageNum];
    PdfPageSource source;
    if (!pdfReadPageSource(assembly, pageBody, source))
        return false;

    const int group = pdfFontGroupForPage(assembly, assembly.job->pages[pageIndex]);
    const std::map<int, std::string> pageFontFiles = pdfPageFontFiles(assembly, info);
    std::map<int, int> remap;
    std::set<int> redirected;
    pdfRemapPageObjects(assembly, info, group, pageFontFiles, remap, redirected);
    pdfWritePageObjects(assembly, info, remap, redirected);
    pdfWritePlacedPage(assembly, assembly.job->pages[pageIndex], source, remap);
    return true;
}
