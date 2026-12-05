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
  include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/windows.cmake")
else()
  include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/macos.cmake")
endif()

# 生成的前端 bundle 必须先于 Mote 构建完成：macOS 把它作为 bundle 资源，
# Windows 在 POST_BUILD 里复制到 exe 同级的 web/ 目录。
add_dependencies(Mote mote_editor_bundle mote_editor_css_bundle)

# 只对本次配置生效：避免缓存把发布态带到同一目录后续的开发构建
# （与 xiaotu / devcard 的 *_RELEASE_BUILD 处理一致）。
unset(MOTE_RELEASE_BUILD CACHE)
