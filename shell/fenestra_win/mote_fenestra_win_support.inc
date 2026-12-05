void LogLine(const std::string &text)
{
    const std::wstring wide = utf8_to_wide(text);
    OutputDebugStringW(wide.c_str());
    OutputDebugStringW(L"\n");
    const std::string path = env_value("MOTE_LOG");
    if (!path.empty()) {
        std::ofstream file(std::filesystem::path(utf8_to_wide(path)),
                           std::ios::app | std::ios::binary);
        if (file)
            file << text << "\n";
    }
}

std::string parent_dir(const std::string &path)
{
    const size_t slash = path.find_last_of("\\/");
    if (slash == std::string::npos)
        return std::string();
    if (slash == 0)
        return path.substr(0, 1);
    return path.substr(0, slash);
}

std::string file_name(const std::string &path)
{
    const size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string documents_dir()
{
    PWSTR raw = nullptr;
    std::string result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &raw)) && raw)
        result = wide_to_utf8(raw);
    if (raw)
        CoTaskMemFree(raw);
    if (result.empty()) {
        wchar_t current[MAX_PATH] = {};
        GetCurrentDirectoryW(MAX_PATH, current);
        result = wide_to_utf8(current);
    }
    return result;
}

bool read_text_file(const std::string &path, std::string *text)
{
    std::ifstream file(std::filesystem::path(utf8_to_wide(path)), std::ios::binary);
    if (!file)
        return false;
    text->assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    *text = mote::normalizeTextEncoding(*text);
    *text = win_encoding::decode_strict_utf8_or_acp(*text);
    return true;
}

bool write_text_file(const std::string &path, const std::string &text)
{
    const std::filesystem::path target(utf8_to_wide(path));
    std::filesystem::path temp = target;
    temp += L".tmp-" + std::to_wstring(GetCurrentProcessId());
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file)
            return false;
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.flush();
        if (!file.good()) {
            file.close();
            std::error_code ignored;
            std::filesystem::remove(temp, ignored);
            return false;
        }
    }

    if (!ReplaceFileW(target.c_str(), temp.c_str(), nullptr,
                      REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr)) {
        const DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND) {
            std::error_code ignored;
            std::filesystem::remove(temp, ignored);
            return false;
        }
        if (!MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            std::error_code ignored;
            std::filesystem::remove(temp, ignored);
            return false;
        }
    }
    return true;
}

std::string with_extension(std::string path, const char *extension)
{
    const size_t slash = path.find_last_of("\\/");
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
        path += std::string(".") + extension;
    return path;
}

int hex_value(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

std::string url_to_local_path(const std::string &text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            const int hi = hex_value(text[i + 1]);
            const int lo = hex_value(text[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>(hi * 16 + lo));
                i += 2;
                continue;
            }
        }
        out.push_back(text[i] == '/' ? '\\' : text[i]);
    }
    return out;
}

std::string canonical_path(const std::string &path)
{
    try {
        std::filesystem::path p(utf8_to_wide(path));
        std::error_code ec;
        std::filesystem::path resolved = std::filesystem::weakly_canonical(p, ec);
        if (!ec)
            return wide_to_utf8(resolved.wstring());
        return wide_to_utf8(std::filesystem::absolute(p).wstring());
    } catch (...) {
        return path;
    }
}

bool same_path(const std::string &a, const std::string &b)
{
    if (a.empty() || b.empty())
        return false;
    std::string left = canonical_path(a);
    std::string right = canonical_path(b);
    for (char &c : left) {
        if (c == '/')
            c = '\\';
        else if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c + ('a' - 'A'));
    }
    for (char &c : right) {
        if (c == '/')
            c = '\\';
        else if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c + ('a' - 'A'));
    }
    return left == right;
}

bool dibHasUsefulAlpha(const std::uint8_t *raw, size_t pixels)
{
    bool any_alpha = false;
    bool any_translucent = false;
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
        const std::uint8_t alpha = raw[pixel * 4 + 3];
        any_alpha = any_alpha || alpha != 0;
        any_translucent = any_translucent || alpha != 255;
    }
    return any_alpha && any_translucent;
}

Microsoft::WRL::ComPtr<IWICBitmapSource> decodeDirectBgraDib(
    IWICImagingFactory *factory, const std::vector<std::uint8_t> &dib,
    const BITMAPINFOHEADER &info)
{
    using Microsoft::WRL::ComPtr;
    if (info.biBitCount != 32 || info.biCompression != BI_RGB || info.biWidth <= 0
        || info.biHeight == 0)
        return nullptr;
    const size_t width = static_cast<size_t>(info.biWidth);
    const size_t height = static_cast<size_t>(info.biHeight < 0 ? -info.biHeight
                                                                 : info.biHeight);
    const size_t stride = width * 4;
    const size_t offset = static_cast<size_t>(info.biSize);
    if (offset < sizeof(BITMAPINFOHEADER) || dib.size() < offset + stride * height
        || !dibHasUsefulAlpha(dib.data() + offset, width * height))
        return nullptr;

    // WIC 的自顶向下/自底向上方向与 DIB 一致，这里统一翻成编码所需的内存序。
    std::vector<std::uint8_t> pixels(stride * height);
    const std::uint8_t *raw = dib.data() + offset;
    const bool top_down = info.biHeight < 0;
    for (size_t row = 0; row < height; ++row) {
        const size_t source_row = top_down ? row : height - 1 - row;
        std::memcpy(pixels.data() + row * stride, raw + source_row * stride, stride);
    }
    ComPtr<IWICBitmap> bitmap;
    if (FAILED(factory->CreateBitmapFromMemory(
            static_cast<UINT>(width), static_cast<UINT>(height),
            GUID_WICPixelFormat32bppBGRA, static_cast<UINT>(stride),
            static_cast<UINT>(pixels.size()), pixels.data(), &bitmap)))
        return nullptr;
    return bitmap;
}

std::vector<std::uint8_t> dibWithFileHeader(const std::vector<std::uint8_t> &dib,
                                            const BITMAPINFOHEADER &info)
{
    BITMAPFILEHEADER file = {};
    file.bfType = 0x4D42;
    file.bfOffBits = static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + info.biSize);
    if (info.biBitCount <= 8) {
        const DWORD colors = info.biClrUsed ? info.biClrUsed : (1u << info.biBitCount);
        file.bfOffBits += colors * 4;
    } else if (info.biCompression == BI_BITFIELDS) {
        file.bfOffBits += 12;
    }
    file.bfSize = static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + dib.size());
    std::vector<std::uint8_t> bmp(file.bfSize);
    std::memcpy(bmp.data(), &file, sizeof(file));
    std::memcpy(bmp.data() + sizeof(file), dib.data(), dib.size());
    return bmp;
}

Microsoft::WRL::ComPtr<IWICBitmapSource> decodePackedDib(
    IWICImagingFactory *factory, const std::vector<std::uint8_t> &dib,
    const BITMAPINFOHEADER &info)
{
    using Microsoft::WRL::ComPtr;
    const std::vector<std::uint8_t> bmp = dibWithFileHeader(dib, info);
    ComPtr<IStream> input;
    input.Attach(SHCreateMemStream(bmp.data(), static_cast<UINT>(bmp.size())));
    if (!input)
        return nullptr;
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromStream(input.Get(), nullptr,
                                                WICDecodeMetadataCacheOnLoad, &decoder)))
        return nullptr;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame)))
        return nullptr;
    return frame;
}

bool encodeWicSourceToPng(IWICImagingFactory *factory, IWICBitmapSource *source,
                          std::vector<std::uint8_t> *png)
{
    using Microsoft::WRL::ComPtr;
    ComPtr<IStream> output;
    output.Attach(SHCreateMemStream(nullptr, 0));
    if (!output)
        return false;
    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))
        || FAILED(encoder->Initialize(output.Get(), WICBitmapEncoderNoCache)))
        return false;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> properties;
    if (FAILED(encoder->CreateNewFrame(&frame, &properties))
        || FAILED(frame->Initialize(properties.Get()))
        || FAILED(frame->WriteSource(source, nullptr))
        || FAILED(frame->Commit()) || FAILED(encoder->Commit()))
        return false;

    STATSTG stat = {};
    if (FAILED(output->Stat(&stat, STATFLAG_NONAME)))
        return false;
    LARGE_INTEGER start = {};
    output->Seek(start, STREAM_SEEK_SET, nullptr);
    png->assign(static_cast<size_t>(stat.cbSize.QuadPart), 0);
    ULONG read = 0;
    if (FAILED(output->Read(png->data(), static_cast<ULONG>(png->size()), &read)))
        return false;
    png->resize(read);
    return !png->empty();
}

// 剪贴板里的 CF_DIB 是裸 BITMAPINFOHEADER + 像素；32bpp 且带真实 alpha 时直接
// 按 BGRA 编码，其余格式补 BMP 文件头后交给 WIC，避免截图粘贴丢透明。
bool encode_dib_to_png(const std::vector<std::uint8_t> &dib, std::vector<std::uint8_t> *png)
{
    if (dib.size() < sizeof(BITMAPINFOHEADER))
        return false;
    BITMAPINFOHEADER info = {};
    std::memcpy(&info, dib.data(), sizeof(info));

    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))))
        return false;
    ComPtr<IWICBitmapSource> source = decodeDirectBgraDib(factory.Get(), dib, info);
    if (!source)
        source = decodePackedDib(factory.Get(), dib, info);
    return source && encodeWicSourceToPng(factory.Get(), source.Get(), png);
}

bool clipboard_has_image()
{
    if (!IsClipboardFormatAvailable(CF_DIB))
        return IsClipboardFormatAvailable(RegisterClipboardFormatW(L"PNG")) != FALSE;
    return true;
}
