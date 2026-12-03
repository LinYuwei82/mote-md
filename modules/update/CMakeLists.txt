# mote_update：自动更新模块（独立 STATIC library）
#
# 职责：版本比较（decideUpdate）、灰度分桶（sha256）+ manifest v2 Ed25519 验签。
# 平台桥接层（shell/mac/updater.mm、shell/win/updater_win.cpp）link 本 target
# 拿到这两个能力。本 target 不依赖任何平台 API，可跨项目复用。
#
# 依赖：mote_core（json + base64，manifest 解析 + base64 编解码）、
#       mote_tweetnacl（纯 C Ed25519，无外部依赖）。

add_library(mote_update STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/src/update.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/update_engine.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/sha256.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/verify_signature.cpp")

# 暴露 include/mote/ 给外部项目（#include "mote/update.h"）
# 同时暴露 repo 根目录（内部 #include "core/json.h" 等）
target_include_directories(mote_update PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${MOTE_REPO_ROOT}")

target_link_libraries(mote_update PUBLIC mote_core mote_tweetnacl)

if(MSVC)
  target_compile_options(mote_update PRIVATE /utf-8 /W4)
else()
  target_compile_options(mote_update PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall>")
endif()

# Fenestra 外壳更新桥接：把 mote 的清单信任锚接到 fns::updater::Keyring，
# 传输 / 下载 / 应用由 Fenestra 负责。只在构建 Fenestra 外壳时启用。
# 注意：fns_updater 由 Fenestra 的 FENESTRA_ENABLE_UPDATER 提供，该开关在
# native/CMakeLists.txt 里随 MOTE_FENESTRA_SHELL 一起打开。
if(MOTE_FENESTRA_SHELL)
  add_library(mote_update_fenestra STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../update-fenestra/src/update_fenestra.cpp")
  target_include_directories(mote_update_fenestra PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../update-fenestra/include")
  target_link_libraries(mote_update_fenestra PUBLIC mote_update fns_updater)
  # fns::updater 公开头文件使用 std::expected（C++23）；上层库统一按 23 编译。
  set_target_properties(mote_update_fenestra PROPERTIES
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED ON)
  if(MSVC)
    target_compile_options(mote_update_fenestra PRIVATE /utf-8 /W4)
  else()
    target_compile_options(mote_update_fenestra PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall>")
  endif()
endif()
