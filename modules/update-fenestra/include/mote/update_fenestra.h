#pragma once

// Fenestra 外壳的更新桥接：把 mote 侧的清单信任锚与验签规则接到
// fns::updater::Keyring 上，mote 只保留清单格式与密钥策略。
// macOS 的下载/安装入口由外壳实现；Windows 的下载与 ApplyStrategy 由外壳接入。
//
// Fenestra 壳不使用 Sparkle，因此这里只登记 Manifest 用途密钥，不登记 appcast 密钥。

#include <string>
#include <string_view>

#include "fns/updater/keyring.h"

namespace mote {

// 清单密钥的 key_id（与发布脚本写入 manifest.json 的 key_id 一致）。
inline constexpr const char *kManifestKeyId = "2026-11";

// 构造只包含 v2 清单公钥的 Keyring。
fns::updater::Keyring makeUpdateKeyring();

// 用 keyring 验证 mote v2 更新清单的 Ed25519 签名：
// 清单顶层 signature（base64 的 64 字节签名）+ 可选 key_id，canonical bytes 由
// mote::canonicalUpdateManifestBytes 生成（与发布端逐字节一致）。
// 清单非法、缺 signature、签名长度不对、找不到密钥或验签失败都返回 false，
// error 给出中文原因。
bool verifyUpdateManifestSignatureWithKeyring(std::string_view manifestText,
                                              const fns::updater::Keyring &keyring,
                                              std::string *error);

} // namespace mote
