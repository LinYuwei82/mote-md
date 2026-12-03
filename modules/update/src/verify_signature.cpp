#include "mote/verify_signature.h"

#include "core/base64.h"
#include "core/json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

// TweetNaCl 是纯 C 上游（无 extern "C" 守卫），这里包一层供 C++ 调用。
extern "C" {
#include "tweetnacl.h"
}

namespace mote {

namespace {

// TweetNaCl 只在 crypto_sign_keypair 里调用 randombytes；客户端只验签不生成
// 密钥。提供一个显式中止的桩，避免链接错误；万一被调用立即失败，不产出弱密钥。
extern "C" void randombytes(unsigned char *, unsigned long long)
{
    std::fputs("randombytes 不应被调用（客户端只用 crypto_sign_open）\n", stderr);
    std::abort();
}

// 与发布端 json.dumps(ensure_ascii=False, sort_keys=True, separators=(",",":"))
// 逐字节一致：
//   - 键排序：JsonValue::Object 用 std::map<std::string>，按 UTF-8 字节序排列，
//     等价于 Python 的 Unicode 码点排序（UTF-8 编码保持码点顺序）；
//   - 字符串：quoteJson 只转义引号、反斜杠与 <0x20 控制字符，非 ASCII 原样以
//     UTF-8 输出（与 ensure_ascii=False 一致）；
//   - 数字：schema 里的数字全是整数（build/size/manifest_version 等，均
//     < 2^53，double 精确表示），整数值不带小数点输出，与 Python 对 int 的
//     输出一致；带小数的值按「最短往返」表示输出（v2 清单不会出现；真出现且
//     序列化不一致时只会让验签失败，安全地拒绝）。
void appendCanonicalNumber(double value, std::string &out)
{
    char buffer[40];
    if (std::isfinite(value) && value == std::floor(value) && std::fabs(value) < 9.007199254740992e15) {
        std::snprintf(buffer, sizeof(buffer), "%lld", static_cast<long long>(value));
        out += buffer;
        return;
    }
    for (int precision = 1; precision <= 17; ++precision) {
        std::snprintf(buffer, sizeof(buffer), "%.*g", precision, value);
        if (std::strtod(buffer, nullptr) == value)
            break;
    }
    out += buffer;
}

void serializeCanonical(const JsonValue &value, std::string &out)
{
    switch (value.type()) {
    case JsonValue::Type::Null:
        out += "null";
        break;
    case JsonValue::Type::Bool:
        out += value.asBool() ? "true" : "false";
        break;
    case JsonValue::Type::Number:
        appendCanonicalNumber(value.asNumber(), out);
        break;
    case JsonValue::Type::String:
        out += quoteJson(value.asString());
        break;
    case JsonValue::Type::Array: {
        out += '[';
        bool first = true;
        for (const JsonValue &item : value.asArray()) {
            if (!first)
                out += ',';
            first = false;
            serializeCanonical(item, out);
        }
        out += ']';
        break;
    }
    case JsonValue::Type::Object: {
        out += '{';
        bool first = true;
        for (const auto &entry : value.asObject()) { // std::map 已按键名排序
            if (!first)
                out += ',';
            first = false;
            out += quoteJson(entry.first);
            out += ':';
            serializeCanonical(entry.second, out);
        }
        out += '}';
        break;
    }
    }
}

void setError(std::string *error, const char *message)
{
    if (error)
        *error = message;
}

void setError(std::string *error, const std::string &message)
{
    if (error)
        *error = message;
}

// 更新协议使用严格标准 Base64：不忽略垃圾字符、不接受 URL-safe 字母。
// 通用 core::base64Decode 用于图片等容错输入，不能用于签名数据。
bool decodeStrictBase64(std::string_view text, std::vector<unsigned char> *out,
                        std::string *error, const char *field)
{
    if (text.empty() || text.size() % 4 != 0) {
        setError(error, std::string("更新信封 ") + field + " 不是合法 Base64 长度");
        return false;
    }
    auto value = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };

    out->clear();
    out->reserve(text.size() / 4 * 3);
    for (std::size_t i = 0; i < text.size(); i += 4) {
        unsigned int chunk = 0;
        int padding = 0;
        for (std::size_t j = 0; j < 4; ++j) {
            const char c = text[i + j];
            if (c == '=') {
                if (i + 4 != text.size() || j < 2 || padding >= 2) {
                    setError(error, std::string("更新信封 ") + field + " 的 Base64 填充非法");
                    return false;
                }
                ++padding;
                chunk <<= 6;
                continue;
            }
            if (padding != 0) {
                setError(error, std::string("更新信封 ") + field + " 的 Base64 填充非法");
                return false;
            }
            const int decoded = value(c);
            if (decoded < 0) {
                setError(error, std::string("更新信封 ") + field + " 含非法 Base64 字符");
                return false;
            }
            chunk = (chunk << 6) | static_cast<unsigned int>(decoded);
        }
        out->push_back(static_cast<unsigned char>((chunk >> 16) & 0xFF));
        if (padding < 2)
            out->push_back(static_cast<unsigned char>((chunk >> 8) & 0xFF));
        if (padding < 1)
            out->push_back(static_cast<unsigned char>(chunk & 0xFF));
    }
    return true;
}

bool verifyEd25519Bytes(const std::string &message,
                        const std::vector<unsigned char> &signature,
                        const unsigned char publicKey[32], std::string *error)
{
    std::vector<unsigned char> signedMessage;
    signedMessage.reserve(64 + message.size());
    signedMessage.insert(signedMessage.end(), signature.begin(), signature.end());
    signedMessage.insert(signedMessage.end(), message.begin(), message.end());
    std::vector<unsigned char> opened(signedMessage.size());
    unsigned long long openedLength = 0;
    if (crypto_sign_open(opened.data(), &openedLength, signedMessage.data(),
                         static_cast<unsigned long long>(signedMessage.size()), publicKey)
        != 0) {
        setError(error, "更新清单签名验证失败（公钥不匹配或清单被改动）");
        return false;
    }
    return true;
}

bool looksLikeEnvelope(const JsonValue &root)
{
    if (root.find("payload") != nullptr)
        return true;
    // 缺少 payload 的畸形信封若仍带 key_id/signature，也按信封报错；
    // 合法 v2 一定有 manifest_version，不能仅因旧清单带 key_id 就误判。
    return root.find("manifest_version") == nullptr && root.find("key_id") != nullptr
        && root.find("signature") != nullptr;
}

} // namespace

bool canonicalUpdateManifestBytes(std::string_view manifestText, std::string *out,
                                  std::string *error)
{
    JsonValue root;
    if (!parseJson(manifestText, root) || !root.isObject()) {
        setError(error, "更新清单不是合法的 JSON 对象");
        return false;
    }

    // 签名覆盖整个对象去掉顶层 signature 字段后的 canonical bytes；其余字段
    // （包括未知字段）全部原样参与。
    out->clear();
    out->push_back('{');
    bool first = true;
    for (const auto &entry : root.asObject()) {
        if (entry.first == "signature")
            continue;
        if (!first)
            out->push_back(',');
        first = false;
        *out += quoteJson(entry.first);
        out->push_back(':');
        serializeCanonical(entry.second, *out);
    }
    out->push_back('}');
    return true;
}

bool parseUpdateManifestEnvelope(std::string_view manifestText,
                                 UpdateManifestEnvelopeData *data, std::string *error)
{
    if (data == nullptr) {
        setError(error, "更新清单输出参数为空");
        return false;
    }
    *data = {};

    JsonValue root;
    if (!parseJson(manifestText, root) || !root.isObject()) {
        setError(error, "更新清单不是合法的 JSON 对象");
        return false;
    }

    if (looksLikeEnvelope(root)) {
        data->format = UpdateManifestFormat::SignedEnvelope;
        for (const auto &entry : root.asObject()) {
            if (entry.first != "payload" && entry.first != "signature"
                && entry.first != "key_id") {
                setError(error, "更新信封包含未知顶层字段：" + entry.first);
                return false;
            }
        }
        const JsonValue *payloadField = root.find("payload");
        const JsonValue *signatureField = root.find("signature");
        const JsonValue *keyIdField = root.find("key_id");
        if (!payloadField || !payloadField->isString() || payloadField->asString().empty()
            || !signatureField || !signatureField->isString()
            || signatureField->asString().empty()) {
            setError(error, "更新信封缺少 payload/signature 或字段类型非法");
            return false;
        }
        // 新信封强制携带 key_id，便于轮换与审计；旧 v2 的可选 key_id 语义不变。
        if (!keyIdField || !keyIdField->isString() || keyIdField->asString().empty()) {
            setError(error, "更新信封缺少 key_id 或字段类型非法");
            return false;
        }
        std::vector<unsigned char> payloadBytes;
        if (!decodeStrictBase64(payloadField->asString(), &payloadBytes, error, "payload")
            || !decodeStrictBase64(signatureField->asString(), &data->signature, error,
                                   "signature")) {
            return false;
        }
        if (data->signature.size() != 64) {
            setError(error, "更新信封的 signature 不是 64 字节 Ed25519 签名");
            return false;
        }
        data->key_id = keyIdField->asString();
        data->message.assign(payloadBytes.begin(), payloadBytes.end());
        return true;
    }

    data->format = UpdateManifestFormat::V2Json;
    const JsonValue *signature = root.find("signature");
    if (!signature || !signature->isString() || signature->asString().empty()) {
        setError(error, "更新清单缺少 signature");
        return false;
    }
    data->signature = base64Decode(signature->asString());
    if (data->signature.size() != 64) {
        setError(error, "更新清单的 signature 不是 64 字节 Ed25519 签名");
        return false;
    }
    if (const JsonValue *keyId = root.find("key_id"); keyId && keyId->isString())
        data->key_id = keyId->asString();
    return canonicalUpdateManifestBytes(manifestText, &data->message, error);
}

bool verifyAndExtractUpdateManifest(std::string_view manifestText,
                                    const unsigned char publicKey[32],
                                    VerifiedUpdateManifest *verified, std::string *error,
                                    std::string_view expectedKeyId)
{
    if (verified == nullptr) {
        setError(error, "更新清单输出参数为空");
        return false;
    }
    verified->payload.clear();

    UpdateManifestEnvelopeData data;
    if (!parseUpdateManifestEnvelope(manifestText, &data, error))
        return false;
    // expectedKeyId 只约束新信封；旧 v2 的 key_id 仍保持可选/仅用于 keyring 选钥的原语义。
    if (data.format == UpdateManifestFormat::SignedEnvelope
        && !expectedKeyId.empty() && data.key_id != expectedKeyId) {
        setError(error, "更新信封 key_id 与客户端内置信任密钥不一致");
        return false;
    }
    if (!verifyEd25519Bytes(data.message, data.signature, publicKey, error))
        return false;

    if (data.format == UpdateManifestFormat::SignedEnvelope) {
        // 验签通过后才解析业务 payload；这里只拒绝嵌套旧签名，完整字段仍由 parse 层检查。
        JsonValue payloadRoot;
        if (!parseJson(data.message, payloadRoot) || !payloadRoot.isObject()) {
            setError(error, "更新信封 payload 不是合法的 JSON 对象");
            return false;
        }
        if (payloadRoot.find("signature") != nullptr) {
            setError(error, "更新信封 payload 不得内嵌旧顶层 signature");
            return false;
        }
    }

    verified->format = data.format;
    verified->payload = std::move(data.message);
    return true;
}

bool verifyUpdateManifestSignature(std::string_view manifestText,
                                   const unsigned char publicKey[32], std::string *error)
{
    VerifiedUpdateManifest verified;
    return verifyAndExtractUpdateManifest(manifestText, publicKey, &verified, error);
}

} // namespace mote
