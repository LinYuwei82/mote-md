#include "mote/update_fenestra.h"

#include "core/base64.h"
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

fns::updater::Keyring makeUpdateKeyring(std::string_view appcast_pub_b64)
{
    fns::updater::Keyring keyring;
    keyring.add({kManifestKeyId, fns::updater::KeyPurpose::Manifest,
                 HexFromBytes(kUpdateManifestPublicKey, sizeof(kUpdateManifestPublicKey))});

    if (!appcast_pub_b64.empty()) {
        const std::vector<std::uint8_t> decoded = base64Decode(appcast_pub_b64);
        if (decoded.size() == 32) {
            keyring.add({kAppcastKeyId, fns::updater::KeyPurpose::Appcast,
                         HexFromBytes(decoded.data(), decoded.size())});
        }
    }
    return keyring;
}

bool verifyUpdateManifestSignatureWithKeyring(std::string_view manifestText,
                                              const fns::updater::Keyring &keyring,
                                              std::string *error)
{
    JsonValue root;
    if (!parseJson(manifestText, root) || !root.isObject()) {
        SetError(error, "更新清单不是合法的 JSON 对象");
        return false;
    }

    const JsonValue *signature = root.find("signature");
    if (!signature || !signature->isString() || signature->asString().empty()) {
        SetError(error, "更新清单缺少 signature");
        return false;
    }
    const std::vector<std::uint8_t> decoded = base64Decode(signature->asString());
    if (decoded.size() != 64) {
        SetError(error, "更新清单的 signature 不是 64 字节 Ed25519 签名");
        return false;
    }

    std::string keyId;
    if (const JsonValue *key = root.find("key_id"); key && key->isString())
        keyId = key->asString();

    std::string canonical;
    if (!canonicalUpdateManifestBytes(manifestText, &canonical, error))
        return false;

    const std::span<const std::byte> message(
        reinterpret_cast<const std::byte *>(canonical.data()), canonical.size());
    const std::span<const std::byte> sig(reinterpret_cast<const std::byte *>(decoded.data()),
                                         decoded.size());
    const std::expected<bool, fns::updater::UpdateError> verified =
        keyring.verify(fns::updater::KeyPurpose::Manifest, keyId, message, sig);
    if (!verified) {
        SetError(error, KeyErrorText(verified.error()));
        return false;
    }
    if (!*verified) {
        SetError(error, "更新清单签名验证失败（公钥不匹配或清单被改动）");
        return false;
    }
    return true;
}

} // namespace mote
