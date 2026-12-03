#include "mote/update_fenestra.h"

#include "core/json.h"
#include "mote/verify_signature.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace mote {

namespace {

std::string HexFromBytes(const unsigned char *bytes, std::size_t size)
{
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(size * 2);
    for (std::size_t i = 0; i < size; ++i) {
        hex.push_back(kDigits[bytes[i] >> 4]);
        hex.push_back(kDigits[bytes[i] & 0x0F]);
    }
    return hex;
}

void SetError(std::string *error, const char *message)
{
    if (error)
        *error = message;
}

const char *KeyErrorText(fns::updater::UpdateError code)
{
    using fns::updater::UpdateError;
    switch (code) {
    case UpdateError::KeyNotFound:
        return "更新清单的签名密钥不在客户端信任列表中";
    case UpdateError::KeyAmbiguous:
        return "更新清单未提供 key_id，无法唯一确定签名密钥";
    case UpdateError::InvalidKey:
        return "更新清单的签名密钥格式非法";
    default:
        return "更新清单签名验证失败";
    }
}

} // namespace

fns::updater::Keyring makeUpdateKeyring()
{
    fns::updater::Keyring keyring;
    keyring.add({kManifestKeyId, fns::updater::KeyPurpose::Manifest,
                 HexFromBytes(kUpdateManifestPublicKey, sizeof(kUpdateManifestPublicKey))});
    return keyring;
}

bool verifyAndExtractUpdateManifestWithKeyring(std::string_view manifestText,
                                               const fns::updater::Keyring &keyring,
                                               VerifiedUpdateManifest *verified,
                                               std::string *error)
{
    if (verified == nullptr) {
        SetError(error, "更新清单输出参数为空");
        return false;
    }
    verified->payload.clear();

    UpdateManifestEnvelopeData data;
    if (!parseUpdateManifestEnvelope(manifestText, &data, error))
        return false;

    const std::span<const std::byte> message(
        reinterpret_cast<const std::byte *>(data.message.data()), data.message.size());
    const std::span<const std::byte> sig(
        reinterpret_cast<const std::byte *>(data.signature.data()), data.signature.size());
    const std::expected<bool, fns::updater::UpdateError> result =
        keyring.verify(fns::updater::KeyPurpose::Manifest, data.key_id, message, sig);
    if (!result) {
        SetError(error, KeyErrorText(result.error()));
        return false;
    }
    if (!*result) {
        SetError(error, "更新清单签名验证失败（公钥不匹配或清单被改动）");
        return false;
    }

    if (data.format == UpdateManifestFormat::SignedEnvelope) {
        // 与单公钥入口一致：只有验签通过后才解析 payload，并拒绝嵌套旧签名。
        JsonValue payloadRoot;
        if (!parseJson(data.message, payloadRoot) || !payloadRoot.isObject()) {
            SetError(error, "更新信封 payload 不是合法的 JSON 对象");
            return false;
        }
        if (payloadRoot.find("signature") != nullptr) {
            SetError(error, "更新信封 payload 不得内嵌旧顶层 signature");
            return false;
        }
    }
    verified->format = data.format;
    verified->payload = std::move(data.message);
    return true;
}

bool verifyUpdateManifestSignatureWithKeyring(std::string_view manifestText,
                                              const fns::updater::Keyring &keyring,
                                              std::string *error)
{
    VerifiedUpdateManifest verified;
    return verifyAndExtractUpdateManifestWithKeyring(manifestText, keyring, &verified, error);
}

} // namespace mote
