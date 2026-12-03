#pragma once

// Fenestra 外壳的更新桥接：把 mote 侧的清单信任锚与验签规则接到
// fns::updater::Keyring 上，「传输 / 下载 / 应用」全部交给 Fenestra，
// mote 只保留清单格式与密钥策略。
//
// 用途分离：Manifest 密钥只签 manifest.json，Appcast 密钥只签 Sparkle appcast，
// 两把密钥互不授权（fns::updater::KeyPurpose 强制区分）。

#include <string>
#include <string_view>

#include "fns/updater/keyring.h"

namespace mote {

// 清单密钥的 key_id（与发布脚本写入 manifest.json 的 key_id 一致）。
inline constexpr const char *kManifestKeyId = "2026-11";
// Sparkle appcast 密钥的 key_id（Appcast 用途内部标识，不参与清单验签）。
inline constexpr const char *kAppcastKeyId = "sparkle";

// 构造更新验签 keyring：
// - 始终登记编译进客户端的清单公钥（Manifest 用途，key_id = kManifestKeyId）；
// - appcast_pub_b64 非空且能解出 32 字节时，登记为 Appcast 用途（key_id = kAppcastKeyId）。
// appcast 编码非法时静默跳过（清单链路不依赖 appcast 密钥）。
fns::updater::Keyring makeUpdateKeyring(std::string_view appcast_pub_b64 = {});

// 用 keyring 验证 mote v2 更新清单的 Ed25519 签名：
// 清单顶层 signature（base64 的 64 字节签名）+ 可选 key_id，canonical bytes 由
// mote::canonicalUpdateManifestBytes 生成（与发布端逐字节一致）。
// 清单非法、缺 signature、签名长度不对、找不到密钥或验签失败都返回 false，
// error 给出中文原因。
bool verifyUpdateManifestSignatureWithKeyring(std::string_view manifestText,
                                              const fns::updater::Keyring &keyring,
                                              std::string *error);

} // namespace mote
