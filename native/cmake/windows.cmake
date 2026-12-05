# 平台目标定义：由 native/CMakeLists.txt 在对应平台分支 include。
# 公共版本、core、测试与前端拼接逻辑留在顶层。

  # ---------------------------------------------------------------- Windows
  set(MOTE_WEBVIEW2_SDK "$ENV{WEBVIEW2_SDK}")
  if(NOT MOTE_WEBVIEW2_SDK)
    set(MOTE_WEBVIEW2_SDK "C:/dev/webview2sdk/pkg")
  endif()
  if(NOT EXISTS "${MOTE_WEBVIEW2_SDK}/build/native/include/WebView2.h")
    message(FATAL_ERROR
      "未找到 WebView2 SDK：请设置 WEBVIEW2_SDK，或把 NuGet 包解压到 C:/dev/webview2sdk/pkg")
  endif()

  string(REPLACE "." ";" MOTE_VERSION_PARTS "${MOTE_VERSION}")
  list(GET MOTE_VERSION_PARTS 0 MOTE_VERSION_MAJOR)
  list(GET MOTE_VERSION_PARTS 1 MOTE_VERSION_MINOR)
  list(GET MOTE_VERSION_PARTS 2 MOTE_VERSION_PATCH)
  set(MOTE_VERSION_COMMA
    "${MOTE_VERSION_MAJOR},${MOTE_VERSION_MINOR},${MOTE_VERSION_PATCH}")
  set(MOTE_WIN_ICON "${MOTE_REPO_ROOT}/resources/win/app.ico")
  # rc.exe 以 .rc 所在目录解析相对路径：把图标拷到生成目录，避免绝对路径转义
  configure_file("${MOTE_WIN_ICON}" "${CMAKE_CURRENT_BINARY_DIR}/app.ico" COPYONLY)
  configure_file("${MOTE_SHELL_WIN}/app.manifest" "${CMAKE_CURRENT_BINARY_DIR}/app.manifest" COPYONLY)
  configure_file(
    "${MOTE_SHELL_WIN}/app.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/app.rc"
    @ONLY)

  add_executable(Mote WIN32
    "${MOTE_SHELL_WIN}/main.cpp"
    "${MOTE_SHELL_WIN}/main_window.cpp"
    "${MOTE_SHELL_WIN}/menus.cpp"
    "${MOTE_SHELL_WIN}/drop_target.cpp"
    "${MOTE_SHELL_WIN}/dialogs.cpp"
    "${MOTE_SHELL_WIN}/about_dialog.cpp"
    "${MOTE_SHELL_WIN}/html_export.cpp"
    "${MOTE_SHELL_WIN}/pdf_export.cpp"
    "${MOTE_SHELL_WIN}/updater_win.cpp"
    "${MOTE_SHELL_WIN}/web_host_view.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/app.rc")

  target_include_directories(Mote PRIVATE
    "${MOTE_WEBVIEW2_SDK}/build/native/include")
  target_link_libraries(Mote PRIVATE
    mote_update win_encoding user32 gdi32 ole32 oleaut32 uuid advapi32 shlwapi shell32 comctl32
    urlmon windowscodecs winhttp bcrypt)
  # Windows 构建号：同版本清单靠 build 判断是否有新构建；默认 0（未知，跳过
  # build 比较仅按 version），发布脚本用 -DMOTE_BUILD=202611180530 覆盖。
  # 同时以字符串形式注入 MOTE_BUILD_STR（纯前 12 位数字，保持客户端整数比较兼容）
  # 和 MOTE_BUILD_HASH（短 git hash，可选，用于发布追溯）。updater_win.cpp 会在二进制里
  # 留一条 "MOTE_BUILD=<digits>" 的可搜索 pattern——guard.py preflight 发布
  # 时会 grep 绿色包/安装包里的 Mote.exe，与 --build 参数比对，防止清单 build
  # 与编译值不一致导致客户端反复提示同一版本（2026-11-19 mote 1.0.4 即因此重发）。
  # Windows 构建号（与 macOS 侧完全一致的门禁体系；开关与默认值在文件顶部统一定义）
  # 统一用 tools/release/gen_build.py 生成（保证 > 线上 manifest.json 的 build 最大值）。
  if(NOT MOTE_BUILD)
    if(MOTE_RELEASE_BUILD)
      message(FATAL_ERROR "发布/出包构建必须显式指定 -DMOTE_BUILD=<build>，推荐：\n  MOTE_BUILD=$(python3 tools/release/gen_build.py --product mote --repo-root .)\n  cmake -B build -DMOTE_RELEASE_BUILD=ON -DMOTE_BUILD=${MOTE_BUILD} ...")
    endif()
    set(MOTE_BUILD "${MOTE_DEFAULT_BUILD}")
    message(WARNING "MOTE_BUILD 未设置，回退到开发占位值 ${MOTE_BUILD}（仅适合本地开发，发布请显式传 -DMOTE_BUILD=<build>，推荐 gen_build.py 生成）")
  endif()
  if(NOT MOTE_BUILD MATCHES "^[0-9]+$")
    message(FATAL_ERROR "MOTE_BUILD 必须是纯数字：${MOTE_BUILD}")
  endif()
  if(MOTE_RELEASE_BUILD AND MOTE_BUILD STREQUAL MOTE_DEFAULT_BUILD)
    message(FATAL_ERROR "发布构建（MOTE_RELEASE_BUILD=ON）不能使用开发默认构建号 ${MOTE_DEFAULT_BUILD}，请用 gen_build.py 生成")
  endif()
  if(NOT MOTE_BUILD_HASH)
    set(MOTE_BUILD_HASH "")
  endif()
  # 字符串宏只放纯数字构建号（三仓同一口径）；hash 通过 MOTE_BUILD_HASH 单独注入
  target_compile_definitions(Mote PRIVATE
    UNICODE _UNICODE NOMINMAX _WIN32_WINNT=0x0A00
    MOTE_VERSION="${MOTE_VERSION}"
    MOTE_BUILD=${MOTE_BUILD}
    MOTE_BUILD_STR="${MOTE_BUILD}"
    MOTE_BUILD_HASH="${MOTE_BUILD_HASH}")
  target_compile_options(Mote PRIVATE /utf-8 /W4 /permissive-)
  # 关闭链接器自动生成的 manifest，改用 app.manifest（Common Controls v6）
  target_link_options(Mote PRIVATE /MANIFEST:NO)

  # 前端资源只有一份：构建时拷到 exe 同级，运行时按 exe 目录定位。
  # 逐文件拷贝而不是 copy_directory：resources/web/src/ 是源码，不能进发布包。
  add_custom_command(TARGET Mote POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:Mote>/web"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${MOTE_REPO_ROOT}/resources/web/editor.html"
      "${MOTE_REPO_ROOT}/resources/web/mermaid.min.js"
      "$<TARGET_FILE_DIR:Mote>/web"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${MOTE_EDITOR_CSS_BUNDLE}" "$<TARGET_FILE_DIR:Mote>/web/editor.css"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${MOTE_EDITOR_BUNDLE}" "$<TARGET_FILE_DIR:Mote>/web/editor.js"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:Mote>/fonts"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${MOTE_REPO_ROOT}/resources/fonts/JetBrainsMono-Light.ttf"
      "$<TARGET_FILE_DIR:Mote>/fonts/JetBrainsMono-Light.ttf"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:Mote>/samples"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${MOTE_REPO_ROOT}/resources/samples/welcome.md"
      "$<TARGET_FILE_DIR:Mote>/samples/welcome.md")

  set(MOTE_WEBVIEW2_LOADER "${MOTE_WEBVIEW2_SDK}/build/native/x64/WebView2Loader.dll")
  if(EXISTS "${MOTE_WEBVIEW2_LOADER}")
    add_custom_command(TARGET Mote POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${MOTE_WEBVIEW2_LOADER}" "$<TARGET_FILE_DIR:Mote>/WebView2Loader.dll")
  else()
    message(WARNING "未找到 ${MOTE_WEBVIEW2_LOADER}，运行时需手动提供 WebView2Loader.dll")
  endif()

  # ---------------------------------------------------------------- MoteFenestraWin
  # Step 2：同一个 core、同一份 resources/web，只把 shell/win 换成 Fenestra 的 Win32 后端。
  if(MOTE_FENESTRA_SHELL)
    if(NOT MOTE_FENESTRA_ROOT OR NOT EXISTS "${MOTE_FENESTRA_ROOT}/CMakeLists.txt")
      message(FATAL_ERROR
        "MOTE_FENESTRA_SHELL=ON 需要 Fenestra 仓库：-DMOTE_FENESTRA_ROOT=<path> 或环境变量 FENESTRA_ROOT")
    endif()
    file(READ "${MOTE_FENESTRA_ROOT}/include/fns/kernel/runtime.h" _mote_fns_runtime_h)
    file(READ "${MOTE_FENESTRA_ROOT}/include/fns/kernel/webview.h" _mote_fns_webview_h)
    foreach(_mote_fns_symbol
        set_clipboard_html clipboard_image_png export_pdf
        set_file_drop_handler perform_standard_edit eval_with_result on_message post_text)
      string(FIND "${_mote_fns_runtime_h}${_mote_fns_webview_h}"
             "${_mote_fns_symbol}" _mote_fns_symbol_pos)
      if(_mote_fns_symbol_pos EQUAL -1)
        message(FATAL_ERROR
          "当前 Fenestra 缺少 MoteFenestraWin 需要的 API: ${_mote_fns_symbol}。"
          "请使用包含这些 API 的 Fenestra 版本（Step 2 以 5175718 为基线）。")
      endif()
    endforeach()

    add_subdirectory("${MOTE_FENESTRA_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/fenestra"
                     EXCLUDE_FROM_ALL)

    add_executable(MoteFenestraWin WIN32
      "${MOTE_SHELL_FENESTRA_WIN}/main.cpp"
      "${MOTE_SHELL_FENESTRA_WIN}/mote_fenestra_win_shell.cpp"
      "${MOTE_SHELL_FENESTRA_WIN}/mote_fenestra_win_menu.cpp"
      "${MOTE_SHELL_FENESTRA_WIN}/mote_fenestra_win_page.cpp"
      # 纯 Win32 的对话框、HTML 图片内联、PDF 打印与更新适配，与旧壳共用实现。
      # about_dialog 不再编入本目标：关于页走框架 AboutOptions（见 shell/fenestra_win/main.cpp）。
      "${MOTE_SHELL_WIN}/dialogs.cpp"
      "${MOTE_SHELL_WIN}/html_export.cpp"
      "${MOTE_SHELL_WIN}/pdf_export.cpp"
      "${MOTE_SHELL_WIN}/updater_win.cpp"
      "${CMAKE_CURRENT_BINARY_DIR}/app.rc")

    target_include_directories(MoteFenestraWin PRIVATE
      "${MOTE_REPO_ROOT}"
      "${MOTE_SHELL_FENESTRA_WIN}"
      "${MOTE_SHELL_WIN}"
      "${MOTE_WEBVIEW2_SDK}/build/native/include")

    target_link_libraries(MoteFenestraWin PRIVATE
      mote_core fns_kernel fns_platform mote_update mote_update_fenestra win_encoding
      user32 gdi32 ole32 oleaut32 uuid advapi32 shlwapi shell32 comctl32
      urlmon windowscodecs winhttp bcrypt)

    target_compile_definitions(MoteFenestraWin PRIVATE
      UNICODE _UNICODE NOMINMAX _WIN32_WINNT=0x0A00
      MOTE_VERSION="${MOTE_VERSION}"
      MOTE_BUILD=${MOTE_BUILD}
      MOTE_BUILD_STR="${MOTE_BUILD}"
      MOTE_BUILD_HASH="${MOTE_BUILD_HASH}"
      MOTE_FENESTRA_UPDATER=1)

    target_compile_options(MoteFenestraWin PRIVATE /utf-8 /W4 /permissive-)
    # app.rc 内嵌 Common Controls v6 manifest，关掉链接器自动生成的 manifest。
    target_link_options(MoteFenestraWin PRIVATE /MANIFEST:NO)

    # Fenestra 头文件使用 C++23（std::expected）；核心库仍是 C++20。
    set_target_properties(MoteFenestraWin PROPERTIES
      CXX_STANDARD 23
      CXX_STANDARD_REQUIRED ON
      OUTPUT_NAME "MoteFenestraWin")

    fns_copy_webview2_loader(MoteFenestraWin)
    add_dependencies(MoteFenestraWin mote_editor_bundle mote_editor_css_bundle)

    add_custom_command(TARGET MoteFenestraWin POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:MoteFenestraWin>/web"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${MOTE_REPO_ROOT}/resources/web/editor.html"
        "${MOTE_REPO_ROOT}/resources/web/mermaid.min.js"
        "$<TARGET_FILE_DIR:MoteFenestraWin>/web"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${MOTE_EDITOR_CSS_BUNDLE}" "$<TARGET_FILE_DIR:MoteFenestraWin>/web/editor.css"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${MOTE_EDITOR_BUNDLE}" "$<TARGET_FILE_DIR:MoteFenestraWin>/web/editor.js"
      COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:MoteFenestraWin>/fonts"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${MOTE_REPO_ROOT}/resources/fonts/JetBrainsMono-Light.ttf"
        "$<TARGET_FILE_DIR:MoteFenestraWin>/fonts/JetBrainsMono-Light.ttf"
      COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:MoteFenestraWin>/samples"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${MOTE_REPO_ROOT}/resources/samples/welcome.md"
        "$<TARGET_FILE_DIR:MoteFenestraWin>/samples/welcome.md")
  endif()
