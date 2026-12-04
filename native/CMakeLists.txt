cmake_minimum_required(VERSION 3.25)

# 原生薄外壳：macOS（AppKit + WKWebView）与 Windows（Win32 + WebView2）。
# 用法：cmake -S native --preset macos-release && cmake --build build/release

if(WIN32)
  project(MoteNative VERSION 0.0.0 LANGUAGES C CXX)
else()
  project(MoteNative VERSION 0.0.0 LANGUAGES C CXX OBJCXX)
endif()

get_filename_component(MOTE_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(MOTE_SHELL_MAC "${MOTE_REPO_ROOT}/shell/mac")
set(MOTE_SHELL_WIN "${MOTE_REPO_ROOT}/shell/win")
set(MOTE_SHELL_FENESTRA_MAC "${MOTE_REPO_ROOT}/shell/fenestra_mac")
set(MOTE_SHELL_FENESTRA_WIN "${MOTE_REPO_ROOT}/shell/fenestra_win")

# Step 1/2：用 Fenestra 的 Cocoa / Win32 外壳构建独立 target（旧 shell/mac、shell/win 保留，随时回滚）。
# Fenestra 是独立仓库；默认不参与构建，显式开启时才要求 FENESTRA_ROOT。
option(MOTE_FENESTRA_SHELL "构建 Fenestra 外壳（macOS: MoteFenestra；Windows: MoteFenestraWin）" OFF)
# Mote 的更新链依赖 Fenestra 的 fns_updater（异步下载 / keyring / ApplyStrategy）。
# 必须在下面 add_subdirectory(fenestra) 之前打开；Fenestra 默认 OFF。
if(MOTE_FENESTRA_SHELL)
  set(FENESTRA_ENABLE_UPDATER ON CACHE BOOL "构建 Fenestra 更新模块（MoteFenestra 依赖）" FORCE)
endif()
set(MOTE_FENESTRA_ROOT "$ENV{FENESTRA_ROOT}" CACHE PATH
    "Fenestra 仓库根目录（也可用环境变量 FENESTRA_ROOT）")
# 兼容直接传 -DFENESTRA_ROOT=... 的写法（与 mdpad 的约定一致）。
if(NOT MOTE_FENESTRA_ROOT AND FENESTRA_ROOT)
  set(MOTE_FENESTRA_ROOT "${FENESTRA_ROOT}" CACHE PATH
      "Fenestra 仓库根目录（也可用环境变量 FENESTRA_ROOT）" FORCE)
endif()

# 发布/出包构建开关：与 xiaotu / devcard 的 *_RELEASE_BUILD 同一语义。
# MOTE_STRICT_BUILD 是历史名字，保留为兼容别名；两个平台分支共用这一处定义。
option(MOTE_RELEASE_BUILD "发布/出包构建：MOTE_BUILD 必须显式提供且不能是占位值" OFF)
if(MOTE_STRICT_BUILD)
  set(MOTE_RELEASE_BUILD ON)
  message(DEPRECATION "MOTE_STRICT_BUILD 已并入 MOTE_RELEASE_BUILD，请改用 -DMOTE_RELEASE_BUILD=ON")
endif()

# 前端 sourcemap：开发构建默认把含源码的 sourcemap 内联进 editor.js，发布构建强制关闭
# （sourcesContent 会随包带出完整前端源码）。editor.js 由页面内联，外部 .map 的相对路径
# 无法稳定解析，因此采用 data URI 内联。
option(MOTE_EDITOR_SOURCEMAP "前端构建内联 sourcemap（开发调试用）" ON)
if(MOTE_RELEASE_BUILD)
  set(MOTE_EDITOR_SOURCEMAP OFF)
endif()
if(MOTE_EDITOR_SOURCEMAP)
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(NOT Python3_Interpreter_FOUND)
    message(STATUS "未找到 Python3，前端 sourcemap 已跳过（退回纯 CMake 拼接）")
    set(MOTE_EDITOR_SOURCEMAP OFF)
  endif()
endif()

# 前端源码唯一来源：resources/web/src/（JS）与 resources/web/src/css/（CSS）。
# 构建时各按自己的 manifest 拼成单个 editor.js / editor.css；运行时仍是单文件，
# 不引入模块加载器，也不改 __MOTE_JS__ / __MOTE_CSS__ 的内联方式。
set(MOTE_EDITOR_SRC_DIR "${MOTE_REPO_ROOT}/resources/web/src")
set(MOTE_EDITOR_MANIFEST "${MOTE_EDITOR_SRC_DIR}/editor.manifest.json")
set(MOTE_EDITOR_BUNDLE "${CMAKE_CURRENT_BINARY_DIR}/web/editor.js")
file(GLOB MOTE_EDITOR_PARTS CONFIGURE_DEPENDS "${MOTE_EDITOR_SRC_DIR}/*.js")
if(MOTE_EDITOR_SOURCEMAP)
  set(MOTE_EDITOR_JS_COMMAND
    "${Python3_EXECUTABLE}"
    "${MOTE_REPO_ROOT}/tools/editor/split_editor.py"
    bundle --target js --sourcemap --out "${MOTE_EDITOR_BUNDLE}")
  set(MOTE_EDITOR_JS_DEP "${MOTE_REPO_ROOT}/tools/editor/split_editor.py")
else()
  set(MOTE_EDITOR_JS_COMMAND
    "${CMAKE_COMMAND}"
    "-DMOTE_EDITOR_SRC_DIR=${MOTE_EDITOR_SRC_DIR}"
    "-DMOTE_EDITOR_MANIFEST=${MOTE_EDITOR_MANIFEST}"
    "-DMOTE_EDITOR_OUT=${MOTE_EDITOR_BUNDLE}"
    -P "${MOTE_REPO_ROOT}/tools/editor/bundle_editor.cmake")
  set(MOTE_EDITOR_JS_DEP "${MOTE_REPO_ROOT}/tools/editor/bundle_editor.cmake")
endif()
add_custom_command(
  OUTPUT "${MOTE_EDITOR_BUNDLE}"
  COMMAND ${MOTE_EDITOR_JS_COMMAND}
  DEPENDS ${MOTE_EDITOR_PARTS}
          "${MOTE_EDITOR_MANIFEST}"
          "${MOTE_EDITOR_JS_DEP}"
  COMMENT "Bundle resources/web/src -> editor.js"
  VERBATIM)
add_custom_target(mote_editor_bundle DEPENDS "${MOTE_EDITOR_BUNDLE}")

set(MOTE_EDITOR_CSS_DIR "${MOTE_EDITOR_SRC_DIR}/css")
set(MOTE_EDITOR_CSS_MANIFEST "${MOTE_EDITOR_SRC_DIR}/css.manifest.json")
set(MOTE_EDITOR_CSS_BUNDLE "${CMAKE_CURRENT_BINARY_DIR}/web/editor.css")
file(GLOB MOTE_EDITOR_CSS_PARTS CONFIGURE_DEPENDS "${MOTE_EDITOR_CSS_DIR}/*.css")
add_custom_command(
  OUTPUT "${MOTE_EDITOR_CSS_BUNDLE}"
  COMMAND "${CMAKE_COMMAND}"
    "-DMOTE_EDITOR_SRC_DIR=${MOTE_EDITOR_CSS_DIR}"
    "-DMOTE_EDITOR_MANIFEST=${MOTE_EDITOR_CSS_MANIFEST}"
    "-DMOTE_EDITOR_OUT=${MOTE_EDITOR_CSS_BUNDLE}"
    -P "${MOTE_REPO_ROOT}/tools/editor/bundle_editor.cmake"
  DEPENDS ${MOTE_EDITOR_CSS_PARTS}
          "${MOTE_EDITOR_CSS_MANIFEST}"
          "${MOTE_REPO_ROOT}/tools/editor/bundle_editor.cmake"
  COMMENT "Bundle resources/web/src/css -> editor.css"
  VERBATIM)
add_custom_target(mote_editor_css_bundle DEPENDS "${MOTE_EDITOR_CSS_BUNDLE}")

# 版本号唯一来源：仓库根的 VERSION.txt（单行 x.y.z）
file(STRINGS "${MOTE_REPO_ROOT}/VERSION.txt" MOTE_VERSION LIMIT_COUNT 1)
if(NOT MOTE_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
  message(FATAL_ERROR "无法从 VERSION.txt 读取版本号")
endif()

set(MOTE_DEFAULT_BUILD "999999999")

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# 多配置生成器（Visual Studio / Xcode）收敛为单配置：项目里只生成这一个配置，
# Debug / RelWithDebInfo 之类的多余配置直接不出现，构建目录里也不会留下它们。
if(CMAKE_CONFIGURATION_TYPES)
  set(MOTE_BUILD_CONFIG "Release" CACHE STRING
      "多配置生成器（VS/Xcode）只保留的单一配置：Release / RelWithDebInfo / Debug")
  set(CMAKE_CONFIGURATION_TYPES "${MOTE_BUILD_CONFIG}" CACHE STRING
      "多配置生成器只保留 ${MOTE_BUILD_CONFIG}" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 静态链接 MSVC 运行库（/MT），避免目标机缺 MSVCP140/VCRUNTIME140
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

# TweetNaCl（公有领域，上游原样引入）：v2 更新清单的 Ed25519 验签。
# 独立静态库，避免工程级告警选项影响第三方源码；客户端只用 crypto_sign_open。
add_library(mote_tweetnacl STATIC
  "${MOTE_REPO_ROOT}/core/third_party/tweetnacl/tweetnacl.c")
target_include_directories(mote_tweetnacl PUBLIC
  "${MOTE_REPO_ROOT}/core/third_party/tweetnacl")
if(MSVC)
  # 消除上游 tweetnacl.c/h 的 C4819（源文件含 UTF-8 BOM）
  target_compile_options(mote_tweetnacl PRIVATE /utf-8)
endif()

# 无平台 API 的核心：macOS 与 Windows 共用（业务逻辑，不含自动更新）
add_library(mote_core STATIC
  "${MOTE_REPO_ROOT}/core/base64.cpp"
  "${MOTE_REPO_ROOT}/core/block_layout.cpp"
  "${MOTE_REPO_ROOT}/core/command_table.cpp"
  "${MOTE_REPO_ROOT}/core/editor_controller.cpp"
  "${MOTE_REPO_ROOT}/core/image_store.cpp"
  "${MOTE_REPO_ROOT}/core/inject_chunks.cpp"
  "${MOTE_REPO_ROOT}/core/js_bridge.cpp"
  "${MOTE_REPO_ROOT}/core/json.cpp"
  "${MOTE_REPO_ROOT}/core/paths.cpp"
  "${MOTE_REPO_ROOT}/core/recent_files.cpp"
  "${MOTE_REPO_ROOT}/core/text_encoding.cpp")
target_include_directories(mote_core PUBLIC "${MOTE_REPO_ROOT}")
# recent_files 只用 SettingsStore 抽象接口头文件（无实现依赖，不构成链接环）
target_include_directories(mote_core PRIVATE "${MOTE_REPO_ROOT}/modules/update/include")

# 自动更新模块（物理独立目录 modules/update/，内部有自己的 CMakeLists.txt）
# 头文件暴露在 modules/update/include/mote/，外部 #include "mote/update.h" 即可。
add_subdirectory("${MOTE_REPO_ROOT}/modules/update"
                 "${CMAKE_CURRENT_BINARY_DIR}/mote_update")

# Windows 编码边界模块（UTF-8 ↔ wide / 路径 / 控制台代码页 / 系统错误文本）。
# POSIX 侧有等价实现，因此各平台都会编译，只是 Windows 侧才真正被用到。
add_subdirectory("${MOTE_REPO_ROOT}/modules/win_encoding"
                 "${CMAKE_CURRENT_BINARY_DIR}/win_encoding")

if(MSVC)
  target_compile_options(mote_core PRIVATE /utf-8 /W4)
else()
  target_compile_options(mote_core PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall>")
endif()

# 无窗口单测：cmake --build build/release && ctest --test-dir build/release
enable_testing()
add_executable(mote_core_tests tests/core_tests.cpp)
target_link_libraries(mote_core_tests PRIVATE mote_update)
target_compile_definitions(mote_core_tests PRIVATE
  MOTE_UPDATE_VECTORS="${CMAKE_CURRENT_SOURCE_DIR}/../tools/release/update_compare_vectors.json"
  MOTE_ENVELOPE_VECTORS="${CMAKE_CURRENT_SOURCE_DIR}/../tools/release/update_envelope_vectors.json")
if(MSVC)
  target_compile_options(mote_core_tests PRIVATE /utf-8 /W4)
else()
  target_compile_options(mote_core_tests PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall>")
endif()
add_test(NAME mote_core_tests COMMAND mote_core_tests)

# 编码模块单测：跨平台可跑（Windows: Win32；macOS: UTF-8/UTF-32 等价实现）。
add_executable(win_encoding_tests tests/win_encoding_tests.cpp)
target_link_libraries(win_encoding_tests PRIVATE win_encoding)
if(MSVC)
  target_compile_options(win_encoding_tests PRIVATE /utf-8 /W4)
else()
  target_compile_options(win_encoding_tests PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall>")
endif()
add_test(NAME win_encoding_tests COMMAND win_encoding_tests)

# Fenestra 更新桥接单测：keyring 选钥、清单验签与用途隔离（复用发布向量）。
if(MOTE_FENESTRA_SHELL)
  add_executable(update_fenestra_tests tests/update_fenestra_tests.cpp)
  target_link_libraries(update_fenestra_tests PRIVATE mote_update_fenestra)
  target_compile_definitions(update_fenestra_tests PRIVATE
    MOTE_ENVELOPE_VECTORS="${CMAKE_CURRENT_SOURCE_DIR}/../tools/release/update_envelope_vectors.json")
  set_target_properties(update_fenestra_tests PROPERTIES
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED ON)
  if(MSVC)
    target_compile_options(update_fenestra_tests PRIVATE /utf-8 /W4)
  else()
    target_compile_options(update_fenestra_tests PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall>")
  endif()
  add_test(NAME update_fenestra_tests COMMAND update_fenestra_tests)
endif()

if(WIN32)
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
else()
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
endif()

# 生成的前端 bundle 必须先于 Mote 构建完成：macOS 把它作为 bundle 资源，
# Windows 在 POST_BUILD 里复制到 exe 同级的 web/ 目录。
add_dependencies(Mote mote_editor_bundle mote_editor_css_bundle)

# 只对本次配置生效：避免缓存把发布态带到同一目录后续的开发构建
# （与 xiaotu / devcard 的 *_RELEASE_BUILD 处理一致）。
unset(MOTE_RELEASE_BUILD CACHE)
