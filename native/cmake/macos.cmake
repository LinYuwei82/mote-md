# 平台目标定义：由 native/CMakeLists.txt 在对应平台分支 include。
# 公共版本、core、测试与前端拼接逻辑留在顶层。

  # ------------------------------------------------------------------ macOS
  if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0")
  endif()
  if(NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64")
  endif()
  set(CMAKE_OBJCXX_STANDARD 20)

  # 前端资源只有一份：直接引用仓库 resources/，构建时拷进 bundle。
  # editor.js / editor.css 不在这里：它们由 resources/web/src 在构建期拼接生成（见文件顶部）。
  set(MOTE_WEB_FILES
    "${MOTE_REPO_ROOT}/resources/web/editor.html"
    "${MOTE_EDITOR_CSS_BUNDLE}"
    "${MOTE_REPO_ROOT}/resources/web/mermaid.min.js"
    "${MOTE_EDITOR_BUNDLE}")
  set(MOTE_FONT_FILES
    "${MOTE_REPO_ROOT}/resources/fonts/JetBrainsMono-Light.ttf")
  set(MOTE_SAMPLE_FILES
    "${MOTE_REPO_ROOT}/resources/samples/welcome.md")
  set(MOTE_ICON_FILES
    "${MOTE_REPO_ROOT}/resources/icons/app.icns")

  set_source_files_properties(${MOTE_WEB_FILES} PROPERTIES
    MACOSX_PACKAGE_LOCATION "Resources/web")
  set_source_files_properties(${MOTE_FONT_FILES} PROPERTIES
    MACOSX_PACKAGE_LOCATION "Resources/fonts")
  set_source_files_properties(${MOTE_SAMPLE_FILES} PROPERTIES
    MACOSX_PACKAGE_LOCATION "Resources/samples")
  set_source_files_properties(${MOTE_ICON_FILES} PROPERTIES
    MACOSX_PACKAGE_LOCATION "Resources")

  # Sparkle 自动更新（纯 Sparkle 方案：Info.plist 键 + framework 拷贝 + 一行初始化）
  # 历史踩坑：检测到缺失时只 WARNING 继续构建，最终 DMG 缺 framework → 自动更新退化
  # 为浏览器下载（2026-11-19 mote 1.0.4 即因此重发）。默认 WARNING 兼容开发机本地跑不
  # 起来 Sparkle 的场景；发布脚本 / CI 传 -DMOTE_RELEASE_BUILD=ON 升级为 FATAL_ERROR。
  set(MOTE_SPARKLE_FRAMEWORK "${MOTE_REPO_ROOT}/resources/Sparkle.framework")

  # Sparkle 2.x 的 tarball 缺 Versions/Current 符号链接（已知缺陷）。
  # 顶层链接 Sparkle -> Versions/Current/Sparkle 如果 Current 不存在会整体断链。
  # 这里自动探测 Versions 下唯一的版本子目录（如 B / C / D …），创建 Current -> <letter> 链接。
  # 这样任何人在任何新机器 setup Sparkle 都不用手动操作。
  if(IS_DIRECTORY "${MOTE_SPARKLE_FRAMEWORK}" AND
     NOT EXISTS "${MOTE_SPARKLE_FRAMEWORK}/Versions/Current" AND
     IS_DIRECTORY "${MOTE_SPARKLE_FRAMEWORK}/Versions")
    file(GLOB SPARKLE_VERSIONS RELATIVE "${MOTE_SPARKLE_FRAMEWORK}/Versions"
         "${MOTE_SPARKLE_FRAMEWORK}/Versions/*")
    list(FILTER SPARKLE_VERSIONS EXCLUDE REGEX "^Current$")
    list(LENGTH SPARKLE_VERSIONS SPARKLE_VER_COUNT)
    if(SPARKLE_VER_COUNT EQUAL 1)
      list(GET SPARKLE_VERSIONS 0 SPARKLE_VER)
      message(STATUS "Sparkle.framework: 自动补建 Versions/Current -> ${SPARKLE_VER} 符号链接（Sparkle tarball 已知缺陷）")
      file(CREATE_LINK "${SPARKLE_VER}" "${MOTE_SPARKLE_FRAMEWORK}/Versions/Current" SYMBOLIC)
    elseif(SPARKLE_VER_COUNT GREATER 1)
      message(WARNING "Sparkle.framework Versions 下有多个目录：${SPARKLE_VERSIONS}，请手动指定 Current")
    endif()
  endif()

  if(NOT EXISTS "${MOTE_SPARKLE_FRAMEWORK}/Sparkle")
    if(MOTE_RELEASE_BUILD)
      message(FATAL_ERROR
        "MOTE_RELEASE_BUILD=ON 但未找到 Sparkle.framework（期望在 ${MOTE_SPARKLE_FRAMEWORK}）。"
        "发布流程要求 Sparkle.framework 必须存在，否则自动更新将退化为打开浏览器下载。"
        "下载：https://github.com/sparkle-project/Sparkle/releases")
    else()
      message(WARNING
        "未找到 Sparkle.framework（期望在 ${MOTE_SPARKLE_FRAMEWORK}），"
        "自动更新将被禁用。下载地址："
        "https://github.com/sparkle-project/Sparkle/releases")
    endif()
    set(MOTE_SPARKLE_ENABLED OFF)
  else()
    set(MOTE_SPARKLE_ENABLED ON)
  endif()

  # appcast 托管 URL；发布脚本可以通过 -DSPARKLE_FEED_URL=... 覆盖
  if(NOT SPARKLE_FEED_URL)
    set(SPARKLE_FEED_URL "https://dl.xiaotu.online/mote/updates/stable/appcast.xml")
  endif()

  # 更新包 EdDSA 验签公钥（Sparkle 2 必填）。对应私钥在发布机
  # ~/.config/mote-updates/，不随仓库分发。
  if(NOT MOTE_SPARKLE_PUBKEY)
    set(MOTE_SPARKLE_PUBKEY "HgCDvW0MQ32HFguQ/jW5fVtQh74lBsXMsyfo0sRLH1Y=")
  endif()

  set(MOTE_EXECUTABLE_NAME "Mote")
  configure_file(
    "${MOTE_SHELL_MAC}/Info.plist.in"
    "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
    @ONLY)

  add_executable(Mote MACOSX_BUNDLE
    ${MOTE_SHELL_MAC}/main.mm
    ${MOTE_SHELL_MAC}/main_window.mm
    ${MOTE_SHELL_MAC}/window_session_mac.mm
    ${MOTE_SHELL_MAC}/menus.mm
    ${MOTE_SHELL_MAC}/dialogs.mm
    ${MOTE_SHELL_MAC}/about_window.mm
    ${MOTE_SHELL_MAC}/pdf_export.mm
    ${MOTE_SHELL_MAC}/html_export.mm
    ${MOTE_SHELL_MAC}/updater.mm
    ${MOTE_SHELL_MAC}/web_host_view.mm
    ${MOTE_WEB_FILES}
    ${MOTE_FONT_FILES}
    ${MOTE_SAMPLE_FILES}
    ${MOTE_ICON_FILES})

  target_compile_options(Mote PRIVATE
    "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>"
    "$<$<COMPILE_LANGUAGE:CXX>:-Wall>"
    "$<$<COMPILE_LANGUAGE:OBJCXX>:-Wall>")

  # macOS 也注入 MOTE_BUILD / MOTE_BUILD_STR / MOTE_BUILD_HASH（和 Windows 完全对齐）
  # updater.mm 里读 MOTE_BUILD_STR 做同版本 build 比较；
  # 缺失时（开发态直接 cmake）回退到开发默认值，WARNING 提示不可发布；
  # 纯数字校验 + MOTE_RELEASE_BUILD=ON 时非零双保险（和小兔 XIAOTU_RELEASE_BUILD=ON 对齐）。
  if(NOT MOTE_BUILD)
    if(MOTE_RELEASE_BUILD)
      message(FATAL_ERROR "发布/出包构建必须显式指定 -DMOTE_BUILD=<build>，推荐：\n  MOTE_BUILD=$(python3 tools/release/gen_build.py --product mote --repo-root .)")
    endif()
    set(MOTE_BUILD "${MOTE_DEFAULT_BUILD}")
    message(WARNING "MOTE_BUILD 未设置，回退到开发占位值 ${MOTE_BUILD}（仅适合本地开发，发布请显式传 -DMOTE_BUILD=<build>，推荐 gen_build.py 生成）")
  endif()
  if(NOT MOTE_BUILD MATCHES "^[0-9]+$")
    message(FATAL_ERROR "MOTE_BUILD 必须是纯数字：${MOTE_BUILD}")
  endif()
  if(MOTE_RELEASE_BUILD AND MOTE_BUILD STREQUAL MOTE_DEFAULT_BUILD)
    message(FATAL_ERROR "发布构建（MOTE_RELEASE_BUILD=ON）不能使用开发默认构建号 ${MOTE_DEFAULT_BUILD}")
  endif()
  if(NOT MOTE_BUILD_HASH)
    set(MOTE_BUILD_HASH "")
  endif()
  target_compile_definitions(Mote PRIVATE
    MOTE_VERSION="${MOTE_VERSION}"
    MOTE_BUILD=${MOTE_BUILD}
    MOTE_BUILD_STR="${MOTE_BUILD}"
    MOTE_BUILD_HASH="${MOTE_BUILD_HASH}")

  target_link_libraries(Mote PRIVATE
    mote_update
    "-framework Cocoa"
    "-framework WebKit"
    "-framework UniformTypeIdentifiers")

  if(MOTE_SPARKLE_ENABLED)
    target_link_libraries(Mote PRIVATE
      "-F${MOTE_REPO_ROOT}/resources"
      "-framework Sparkle")
    # Sparkle 2 的头文件以 <Sparkle/Sparkle.h> 引入（与小兔 / DevCard 一致），
    # 编译期同样需要 framework 搜索路径，否则 __has_include 判不到
    target_compile_options(Mote PRIVATE "-F${MOTE_REPO_ROOT}/resources")
    # Sparkle 的 install name 是 @rpath/Sparkle.framework/...，必须给出 rpath，
    # 否则运行时 dyld 报 "no LC_RPATH's found" 直接起不来
    target_link_options(Mote PRIVATE
      "-Wl,-rpath,@executable_path/../Frameworks")
    # 让 Xcode/Ninja 找到 Sparkle.framework 的 Headers
    target_include_directories(Mote PRIVATE
      "${MOTE_SPARKLE_FRAMEWORK}/Headers")
  endif()

  set_target_properties(Mote PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "Mote"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.mote.Mote"
    MACOSX_BUNDLE_BUNDLE_VERSION "${MOTE_BUILD}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${MOTE_VERSION}"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist")

  if(MOTE_SPARKLE_ENABLED)
    # 构建后把 Sparkle.framework 拷进 .app/Contents/Frameworks/
    # 必须用 ditto 解开 symlink（codesign --deep 遇到 framework 根目录的 symlink
    # 指向 .app bundle 时会报 "bundle format is ambiguous"）
    add_custom_command(TARGET Mote POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory
        "$<TARGET_BUNDLE_CONTENT_DIR:Mote>/Frameworks"
      COMMAND ditto "${MOTE_SPARKLE_FRAMEWORK}"
        "$<TARGET_BUNDLE_CONTENT_DIR:Mote>/Frameworks/Sparkle.framework"
      COMMENT "Copy Sparkle.framework into .app bundle (symlinks resolved)")
  endif()

  # ---------------------------------------------------------------- MoteFenestra
  # 独立 target：同一个 core、同一份 resources/web，只把 AppKit 外壳换成 Fenestra。
  if(MOTE_FENESTRA_SHELL)
    if(NOT MOTE_FENESTRA_ROOT OR NOT EXISTS "${MOTE_FENESTRA_ROOT}/CMakeLists.txt")
      message(FATAL_ERROR
        "MOTE_FENESTRA_SHELL=ON 需要 Fenestra 仓库：-DMOTE_FENESTRA_ROOT=<path> 或环境变量 FENESTRA_ROOT")
    endif()

    # Step 1 用到的 Fenestra 能力：结构化剪贴板/图片、文件拖放、标准编辑、
    # PDF 导出、带结果 eval。当前 Fenestra 工作树已包含（HEAD 尚未提交）。
    # 提前给出明确报错，避免落到 C++ 编译错误里。
    file(READ "${MOTE_FENESTRA_ROOT}/include/fns/kernel/runtime.h" _mote_fns_runtime_h)
    file(READ "${MOTE_FENESTRA_ROOT}/include/fns/kernel/webview.h" _mote_fns_webview_h)
    foreach(_mote_fns_symbol
        set_clipboard_html clipboard_image_png export_pdf
        set_file_drop_handler perform_standard_edit eval_with_result)
      string(FIND "${_mote_fns_runtime_h}${_mote_fns_webview_h}"
             "${_mote_fns_symbol}" _mote_fns_symbol_pos)
      if(_mote_fns_symbol_pos EQUAL -1)
        message(FATAL_ERROR
          "当前 Fenestra 缺少 MoteFenestra 需要的 API: ${_mote_fns_symbol}。"
          "Step 1 按 Fenestra 工作树（含未提交的 kernel/platform 改动）验证，"
          "请使用包含这些 API 的 Fenestra 版本。")
      endif()
    endforeach()

    # EXCLUDE_FROM_ALL：只构建 MoteFenestra 依赖的 fns_kernel / fns_platform 等，
    # 不把 Fenestra 的测试与样例拖进默认构建。
    # Fenestra 的 .mm 与头文件同样按 C++23 编译（std::expected）；本目录为旧壳
    # 设过 CMAKE_OBJCXX_STANDARD=20，这里临时切到 23，返回后恢复。
    set(_mote_saved_objcxx_standard "${CMAKE_OBJCXX_STANDARD}")
    set(_mote_saved_objcxx_required "${CMAKE_OBJCXX_STANDARD_REQUIRED}")
    set(CMAKE_OBJCXX_STANDARD 23)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
    add_subdirectory("${MOTE_FENESTRA_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/fenestra"
                     EXCLUDE_FROM_ALL)
    set(CMAKE_OBJCXX_STANDARD "${_mote_saved_objcxx_standard}")
    set(CMAKE_OBJCXX_STANDARD_REQUIRED "${_mote_saved_objcxx_required}")

    set(MOTE_FENESTRA_EXECUTABLE_NAME "MoteFenestra")
    # Fenestra 壳不使用 Sparkle/appcast：直接读取 v2 manifest.json。
    # MOTE_UPDATE_URL 仍可在运行时覆盖（本地联调）。
    set(MOTE_UPDATE_MANIFEST_URL
      "https://dl.xiaotu.online/mote/updates/stable/manifest.json"
      CACHE STRING "Fenestra macOS 壳的 v2 更新清单地址")
    configure_file(
      "${MOTE_SHELL_FENESTRA_MAC}/Info.plist.in"
      "${CMAKE_CURRENT_BINARY_DIR}/Info-fenestra.plist"
      @ONLY)

    add_executable(MoteFenestra MACOSX_BUNDLE
      ${MOTE_SHELL_FENESTRA_MAC}/main.mm
      ${MOTE_SHELL_FENESTRA_MAC}/mote_fenestra_shell.mm
      ${MOTE_SHELL_MAC}/window_session_mac.mm
      ${MOTE_SHELL_FENESTRA_MAC}/mote_fenestra_menus.mm
      ${MOTE_SHELL_FENESTRA_MAC}/mote_fenestra_page.mm
      # 纯 AppKit 的对话框、导出图片内联与 A4 分页 PDF 导出，与旧壳共用实现。
      ${MOTE_SHELL_MAC}/dialogs.mm
      ${MOTE_SHELL_MAC}/html_export.mm
      ${MOTE_SHELL_MAC}/pdf_export.mm
      # 更新壳：v2 清单验签、zip 下载与 Fenestra bundle 交换，不链接 Sparkle。
      ${MOTE_SHELL_MAC}/updater.mm
      ${MOTE_WEB_FILES}
      ${MOTE_FONT_FILES}
      ${MOTE_SAMPLE_FILES}
      ${MOTE_ICON_FILES})

    target_include_directories(MoteFenestra PRIVATE
      "${MOTE_REPO_ROOT}"
      "${MOTE_SHELL_FENESTRA_MAC}"
      "${MOTE_SHELL_MAC}")

    target_compile_options(MoteFenestra PRIVATE
      "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>"
      "$<$<COMPILE_LANGUAGE:CXX>:-Wall>"
      "$<$<COMPILE_LANGUAGE:OBJCXX>:-Wall>")

    # Fenestra 的头文件用 C++23（std::expected）；外壳 .mm 也按 C++23 编译。
    set_target_properties(MoteFenestra PROPERTIES
      OBJCXX_STANDARD 23
      OBJCXX_STANDARD_REQUIRED ON
      CXX_STANDARD 20
      CXX_STANDARD_REQUIRED ON
      MACOSX_BUNDLE_BUNDLE_NAME "MoteFenestra"
      MACOSX_BUNDLE_GUI_IDENTIFIER "com.mote.MoteFenestra"
      MACOSX_BUNDLE_BUNDLE_VERSION "${MOTE_BUILD}"
      MACOSX_BUNDLE_SHORT_VERSION_STRING "${MOTE_VERSION}"
      MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info-fenestra.plist")

    target_compile_definitions(MoteFenestra PRIVATE
      MOTE_VERSION="${MOTE_VERSION}"
      MOTE_BUILD=${MOTE_BUILD}
      MOTE_FENESTRA_UPDATER=1
      MOTE_UPDATE_MANIFEST_URL="${MOTE_UPDATE_MANIFEST_URL}")

    target_link_libraries(MoteFenestra PRIVATE
      mote_core
      mote_update_fenestra
      fns_kernel
      fns_platform
      "-framework Cocoa"
      "-framework WebKit"
      "-framework UniformTypeIdentifiers")

    # 不在此链接或拷贝 Sparkle：Fenestra 壳只使用 v2 manifest + app zip 自动交换。
    # 清掉旧构建树遗留的副本，避免增量构建把已废弃 framework 继续带进 app。
    add_custom_command(TARGET MoteFenestra POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E rm -rf
        "$<TARGET_BUNDLE_CONTENT_DIR:MoteFenestra>/Frameworks/Sparkle.framework"
      COMMENT "Remove stale Sparkle.framework from MoteFenestra.app")

    add_dependencies(MoteFenestra mote_editor_bundle mote_editor_css_bundle)
  endif()
