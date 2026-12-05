// Fenestra 下载成功后的两种安装形态及旧版手动回退。

void launch_fenestra_installer(HWND hwnd, const std::filesystem::path &dest)
{
    // 实际安装器是 Inno Setup（mote.iss）：参数语义与旧壳一致。
    // runner 只负责拉起安装器并返回 0；安装完成后由 /RELAUNCH=1 重启。
    fns::updater::NsisOptions nsis_options;
    nsis_options.silent_args =
        "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CLOSEAPPLICATIONS /RELAUNCH=1";
    const std::wstring installer = dest.wstring();
    const std::wstring installer_args = utf8_to_wide(nsis_options.silent_args);
    nsis_options.runner = [installer, installer_args](const std::string &) -> int {
        const HINSTANCE launched =
            ShellExecuteW(nullptr, L"open", installer.c_str(), installer_args.c_str(),
                          nullptr, SW_SHOWNORMAL);
        return reinterpret_cast<INT_PTR>(launched) > 32 ? 0 : 1;
    };
    auto strategy = fns::updater::make_nsis_strategy(std::move(nsis_options));
    const auto applied = fns::updater::apply_update(dest, *strategy);
    if (!applied) {
        MoteAlert(hwnd, L"无法启动安装程序",
                  "更新包已下载，请手动运行：\n" + wide_to_utf8(dest.wstring()));
        return;
    }
    if (log_enabled())
        update_log("installer launched, quitting");
    if (g_quit)
        g_quit();
}

bool apply_fenestra_green_tree(const std::filesystem::path &dir,
                               const std::filesystem::path &dest,
                               std::filesystem::path &package_exe,
                               std::filesystem::path &install_root, std::error_code &ec)
{
    // 绿色包：解压到临时目录 → 整树替换当前安装目录 → 启动新版本。
    const std::filesystem::path extract_dir = dir / L"extracted";
    std::filesystem::remove_all(extract_dir, ec);
    std::filesystem::create_directories(extract_dir, ec);
    const std::filesystem::path current = current_executable_path();
    const std::wstring preferred_name =
        current.empty() ? L"Mote.exe" : current.filename().wstring();
    if (!extract_zip(dest, extract_dir))
        return false;

    package_exe = find_package_executable(extract_dir, preferred_name);
    if (package_exe.empty())
        return false;
    install_root = current.parent_path();
    auto strategy = fns::updater::make_green_tree_strategy(install_root);
    return static_cast<bool>(
        fns::updater::apply_update(package_exe.parent_path(), *strategy));
}

void finish_fenestra_green_update(HWND hwnd, const std::filesystem::path &package_exe,
                                  const std::filesystem::path &install_root)
{
    const std::filesystem::path relaunch = install_root / package_exe.filename();
    const HINSTANCE launched =
        ShellExecuteW(nullptr, L"open", relaunch.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(launched) <= 32) {
        MoteAlert(hwnd, L"更新已完成",
                  "新版本已就位，请手动启动：\n" + wide_to_utf8(relaunch.wstring()));
    }
    if (log_enabled())
        update_log("green tree applied, quitting");
    if (g_quit)
        g_quit();
}

void show_fenestra_manual_package(HWND hwnd, const std::filesystem::path &dest)
{
    // 回退：保持旧行为，让用户手动解压覆盖。
    MoteAlert(hwnd, L"更新包已下载",
              "已通过清单签名与 SHA256 校验：\n" + wide_to_utf8(dest.wstring())
                  + "\n\n将打开所在文件夹并退出 Mote，解压覆盖后重新打开即可。");
    const std::wstring args = L"/select,\"" + dest.wstring() + L"\"";
    ShellExecuteW(hwnd, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    if (g_quit)
        g_quit();
}
