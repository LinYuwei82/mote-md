void Shell::showStatus(const std::string &text)
{
    if (controller_ && controller_->pageReady()) {
        pending_status_.clear();
        evaluate(mote::js::statusMessage(text));
    } else {
        pending_status_ = text;
    }
}

void Shell::openExternal(const std::string &url)
{
    std::string target = url;
    if (target.empty() || target[0] == '#')
        return;
    if (target.rfind("http://", 0) == 0 || target.rfind("https://", 0) == 0
        || target.rfind("mailto:", 0) == 0) {
        ShellExecuteW(nullptr, L"open", utf8_to_wide(target).c_str(), nullptr, nullptr,
                      SW_SHOWNORMAL);
        return;
    }
    if (target.rfind("file://", 0) == 0)
        target = url_to_local_path(target.substr(7));
    else if (target.rfind("file:", 0) == 0)
        target = url_to_local_path(target.substr(5));
    if (target.find("://") != std::string::npos) {
        showStatus("不支持打开的链接类型：" + target);
        return;
    }
    if (target.size() > 1 && target[1] != ':')
        target = doc_.directory + "\\" + target;
    std::error_code ec;
    if (!std::filesystem::exists(std::filesystem::path(utf8_to_wide(target)), ec)) {
        MoteAlert(hwnd_, L"链接目标不存在", "找不到链接指向的文件：\n" + target);
        return;
    }
    if (mote::isMarkdownPath(target)) {
        prepareForReplace(AfterSave::OpenPath, target);
        return;
    }
    ShellExecuteW(nullptr, L"open", utf8_to_wide(target).c_str(), nullptr, nullptr,
                  SW_SHOWNORMAL);
}

void Shell::applyTheme()
{
    if (controller_)
        controller_->setTheme(view_.dark ? "dark" : "light");
    rebuildMenu();
}

bool Shell::systemIsDark() const
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                      KEY_QUERY_VALUE, &key)
        != ERROR_SUCCESS)
        return false;
    DWORD value = 1;
    DWORD size = sizeof(value);
    DWORD type = 0;
    const bool ok = RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, &type,
                                     reinterpret_cast<LPBYTE>(&value), &size)
            == ERROR_SUCCESS
        && type == REG_DWORD;
    RegCloseKey(key);
    return ok && value == 0;
}
