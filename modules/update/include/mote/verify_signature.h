#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mote {

// 更新清单 v2 的 Ed25519 公钥（trust anchor，编译进客户端）。
// hex：9775c126ac2355c0c6b82089560c9428686bc496323f8b0a80a1d4caed610a72，
// 与 Sparkle EdDSA 公钥（native/CMakeLists.txt 的 MOTE_SPARKLE_PUBKEY）是
// 两把独立密钥：清单密钥 2026-11-18 轮换，只用于 manifest.json 签名。
// 私钥只在发布机 ~/.config/mote-updates/（ed25519_seed.b64）；
// 轮换密钥 = 新 key_id + 新公钥随下一个客户端版本发布。
// 单公钥路径同时固定 key id；keyring 路径则按外层/正文 key id 选钥。
inline constexpr std::string_view kUpdateManifestKeyId = "2026-11";

inline constexpr unsigned char kUpdateManifestPublicKey[32] = {
    0x97, 0x75, 0xc1, 0x26, 0xac, 0x23, 0x55, 0xc0, 0xc6, 0xb8, 0x20, 0x89,
    0x56, 0x0c, 0x94, 0x28, 0x68, 0x6b, 0xc4, 0x96, 0x32, 0x3f, 0x8b, 0x0a,
    0x80, 0xa1, 0xd4, 0xca, 0xed, 0x61, 0x0a, 0x72,
};

// 验证更新清单的 Ed25519 签名，兼容旧 v2 与独立信封；不返回 payload。
// 旧 v2 取去掉顶层 signature 后的 canonical bytes；信封取解码后的 payload 原始字节。
// 清单非法、缺 signature、signature 长度不对或验签不通过都返回 false。
bool verifyUpdateManifestSignature(std::string_view manifestText,
                                   const unsigned char publicKey[32], std::string *error);

// 清单外层格式。Payload 是验签后可交给 parseUpdateManifest 的 v2 正文
// （旧 v2 为 canonical bytes，信封为原始解码字节）；原始响应由调用方保留用于安装复验。
enum class UpdateManifestFormat { V2Json, SignedEnvelope };

struct VerifiedUpdateManifest {
    UpdateManifestFormat format = UpdateManifestFormat::V2Json;
    std::string payload;
};

// 供 keyring 桥接复用的外层解析结果；message/signature 均为原始字节。
struct UpdateManifestEnvelopeData {
    UpdateManifestFormat format = UpdateManifestFormat::V2Json;
    std::string key_id;
    std::string message;
    std::vector<std::uint8_t> signature;
};

// 解析外层并解码，不做密码学验签。调用方必须验签成功后才能解析 message 业务内容。
bool parseUpdateManifestEnvelope(std::string_view manifestText,
                                 UpdateManifestEnvelopeData *data, std::string *error);

// 统一入口：自动识别 {payload,signature,key_id} 信封或旧 v2 内嵌 signature。
// 信封先严格解码并验证原始 payload，再解析业务 JSON；不会重排 payload 后验签。
bool verifyAndExtractUpdateManifest(std::string_view manifestText,
                                    const unsigned char publicKey[32],
                                    VerifiedUpdateManifest *verified, std::string *error,
                                    std::string_view expectedKeyId = {});

// 计算清单的 canonical bytes（去掉顶层 signature、键排序、紧凑、UTF-8），语义与
// 发布端 Python json.dumps(sort_keys=True, separators=(",",":"), ensure_ascii=False)
// 逐字节一致。独立暴露是为无窗口单测：单测直接比对发布工具产出的 canonical bytes。
bool canonicalUpdateManifestBytes(std::string_view manifestText, std::string *out,
                                  std::string *error);

} // namespace mote
