int pdfWriteDocumentRoots(PdfAssembleContext &assembly)
{
    std::string kids = "[";
    for (int ref : assembly.pageRefs)
        kids += " " + std::to_string(ref) + " 0 R";
    kids += " ]";
    assembly.objects[assembly.pagesNum] = "<< /Type /Pages /Count "
        + std::to_string(assembly.pageRefs.size()) + " /Kids " + kids + " >>";
    const int catalogNum = assembly.nextNum++;
    assembly.objects[catalogNum] = "<< /Type /Catalog /Pages "
        + std::to_string(assembly.pagesNum) + " 0 R >>";
    return catalogNum;
}

std::string pdfSerializeObjects(const PdfAssembleContext &assembly,
                                std::vector<size_t> &offsets)
{
    std::string out = "%PDF-1.3\n%\xE2\xE3\xCF\xD3\n";
    offsets.assign(static_cast<size_t>(assembly.nextNum), 0);
    for (int num = 1; num < assembly.nextNum; ++num) {
        const auto it = assembly.objects.find(num);
        if (it == assembly.objects.end())
            continue;
        offsets[static_cast<size_t>(num)] = out.size();
        out += std::to_string(num) + " 0 obj\n" + it->second + "\nendobj\n";
    }
    return out;
}

NSData *pdfSerializeDocument(PdfAssembleContext &assembly, int catalogNum)
{
    std::vector<size_t> offsets;
    std::string out = pdfSerializeObjects(assembly, offsets);
    const size_t xrefOff = out.size();
    out += "xref\n0 " + std::to_string(assembly.nextNum) + "\n";
    out += "0000000000 65535 f \n";
    for (int num = 1; num < assembly.nextNum; ++num) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%010zu 00000 n \n",
                 offsets[static_cast<size_t>(num)]);
        out += buf;
    }
    out += "trailer\n<< /Size " + std::to_string(assembly.nextNum) + " /Root "
        + std::to_string(catalogNum) + " 0 R >>\nstartxref\n" + std::to_string(xrefOff)
        + "\n%%EOF\n";
    return [NSData dataWithBytes:out.data() length:out.size()];
}
