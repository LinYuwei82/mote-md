class RegStore final : public mote::SettingsStore
{
public:
    std::string getString(const std::string &key) override
    {
        HKEY hkey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Mote", 0, KEY_QUERY_VALUE, &hkey)
            != ERROR_SUCCESS)
            return std::string();
        wchar_t buffer[8192] = {};
        DWORD size = sizeof(buffer);
        DWORD type = 0;
        const bool ok = RegQueryValueExW(hkey, utf8_to_wide(key).c_str(), nullptr, &type,
                                         reinterpret_cast<LPBYTE>(buffer), &size)
                == ERROR_SUCCESS
            && type == REG_SZ;
        RegCloseKey(hkey);
        return ok ? wide_to_utf8(buffer) : std::string();
    }
    void setString(const std::string &key, const std::string &value) override
    {
        HKEY hkey = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Mote", 0, nullptr, 0, KEY_SET_VALUE,
                            nullptr, &hkey, nullptr)
            != ERROR_SUCCESS)
            return;
        const std::wstring wide = utf8_to_wide(value);
        const DWORD bytes = static_cast<DWORD>((wide.size() + 1) * sizeof(wchar_t));
        RegSetValueExW(hkey, utf8_to_wide(key).c_str(), 0, REG_SZ,
                       reinterpret_cast<const BYTE *>(wide.c_str()), bytes);
        RegCloseKey(hkey);
    }
    void clearString(const std::string &key) override
    {
        HKEY hkey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Mote", 0, KEY_SET_VALUE, &hkey)
            == ERROR_SUCCESS) {
            RegDeleteValueW(hkey, utf8_to_wide(key).c_str());
            RegCloseKey(hkey);
        }
    }
    std::string newInstallId() override { return std::string(); }
};

mote::RecentFiles &recent_files()
{
    static RegStore store;
    static mote::RecentFiles recent(store);
    return recent;
}

std::string env_string(const char *name)
{
    return env_value(name);
}
