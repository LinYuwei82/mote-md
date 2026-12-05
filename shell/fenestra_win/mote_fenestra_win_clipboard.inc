bool Shell::hasClipboardImage() const
{
    return clipboard_has_image();
}

bool Shell::pasteClipboardImageShortcut()
{
    if (view_.source || !controller_)
        return false;
    if (!hasClipboardImage())
        return false;
    controller_->clipboardCommand("paste");
    return true;
}

bool Shell::clipboardImage(std::vector<std::uint8_t> *bytes, std::string *mime)
{
    if (!bytes || !mime)
        return false;
    if (runtime_) {
        const auto png = runtime_->clipboard_image_png();
        if (png && !png->empty()) {
            bytes->assign(png->begin(), png->end());
            *mime = "image/png";
            return true;
        }
    }

    // Fenestra 只读剪贴板里的 PNG 格式；截图工具常只给 CF_DIB，这里补一条解码路径。
    if (!OpenClipboard(hwnd_))
        return false;
    bool ok = false;
    if (HANDLE handle = GetClipboardData(CF_DIB)) {
        if (const auto *data = static_cast<const std::uint8_t *>(GlobalLock(handle))) {
            const SIZE_T size = GlobalSize(handle);
            std::vector<std::uint8_t> dib(data, data + size);
            GlobalUnlock(handle);
            std::vector<std::uint8_t> png;
            if (encode_dib_to_png(dib, &png) && !png.empty()) {
                *bytes = std::move(png);
                *mime = "image/png";
                ok = true;
            }
        }
    }
    CloseClipboard();
    return ok;
}
