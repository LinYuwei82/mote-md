// Fenestra 更新桥接单测：keyring 选钥、清单验签、用途隔离。
// 复用 core_tests 里由 tools/release/manifest_v2.py 生成的交叉验证向量。

#include "core/json.h"
#include "mote/update_fenestra.h"
#include "mote/verify_signature.h"

#include <fstream>
#include <iterator>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int gChecks = 0;
static int gFailures = 0;

static void reportFailure(const char *file, int line, const std::string &what)
{
    ++gFailures;
    std::fprintf(stderr, "FAIL %s:%d  %s\n", file, line, what.c_str());
}

#define CHECK(expr)                                                              \
    do {                                                                         \
        ++gChecks;                                                               \
        if (!(expr))                                                             \
            reportFailure(__FILE__, __LINE__, "断言失败：" #expr);                \
    } while (false)

#define CHECK_EQ(actual, expected)                                               \
    do {                                                                         \
        ++gChecks;                                                               \
        if (!((actual) == (expected)))                                           \
            reportFailure(__FILE__, __LINE__, "断言失败：" #actual);              \
    } while (false)

// 与 core_tests.cpp 相同的测试向量（RFC 8032 自检种子签名，key_id 2026-11）。
static const unsigned char kTestPublicKey[32] = {
    0xd7, 0x5a, 0x98, 0x01, 0x82, 0xb1, 0x0a, 0xb7, 0xd5, 0x4b, 0xfe, 0xd3,
    0xc9, 0x64, 0x07, 0x3a, 0x0e, 0xe1, 0x72, 0xf3, 0xda, 0xa6, 0x23, 0x25,
    0xaf, 0x02, 0x1a, 0x68, 0xf7, 0x07, 0x51, 0x1a,
};

static const char kSignedManifest[] = R"manifest({
  "channel": "stable",
  "key_id": "2026-11",
  "manifest_version": 2,
  "platforms": {
    "macos": {
      "artifacts": {
        "dmg": {
          "sha256": "ac2348937a860bd2091befd75988b77233455641bfccd100db8a1e47c7be1fce",
          "size": 14,
          "url": "https://dl.xiaotu.online/mote/mote-1.0.1-macos-arm64.dmg"
        }
      },
      "build": 0,
      "min_os": "14.0",
      "rollout_percent": 100,
      "version": "1.0.1"
    },
    "windows": {
      "artifacts": {
        "portable": {
          "sha256": "a597a9f1c78ab2d05f641cfa267dd5ac8138f266608d51202a246182910e2727",
          "size": 17,
          "url": "https://dl.xiaotu.online/mote/mote-1.0.2-win64-portable.zip"
        },
        "setup": {
          "sha256": "1d0f8f8879e667e6f81fcc8d03a1b1ed4acefbb9f29690e67ac544552eba5d05",
          "size": 14,
          "url": "https://dl.xiaotu.online/mote/mote-1.0.2-win64-setup.exe"
        }
      },
      "build": 202611180530,
      "min_os": "10.0",
      "notes_url": "https://dl.xiaotu.online/mote/release-notes-1.0.2.html",
      "rollout_percent": 100,
      "version": "1.0.2"
    }
  },
  "product": "mote",
  "signature": "TLcaBLwQQzSzILfEObbMhBS/jhwGEeRaxQtgrpZdWyVAbpuKTVnnw2qCE0XUqHiFbrGkeZgEMqH4s5eNbdSzAw==",
  "updated_at": "2026-11-18T07:00:58Z"
})manifest";

// 第二把密钥（种子 0x42）签出的清单，key_id = sparkle-test。
static const unsigned char kSecondPublicKey[32] = {
    0x21, 0x52, 0xf8, 0xd1, 0x9b, 0x79, 0x1d, 0x24, 0x45, 0x32, 0x42, 0xe1,
    0x5f, 0x2e, 0xab, 0x6c, 0xb7, 0xcf, 0xfa, 0x7b, 0x6a, 0x5e, 0xd3, 0x00,
    0x97, 0x96, 0x0e, 0x06, 0x98, 0x81, 0xdb, 0x12,
};

static const char kSecondSignedManifest[] = R"manifest({"manifest_version":2,"product":"mote","channel":"stable","key_id":"sparkle-test","updated_at":"2026-11-18T04:48:54Z","platforms":{"macos":{"version":"1.0.1","build":0,"min_os":"14.0","artifacts":{"dmg":{"url":"https://example.test/mote.dmg","size":14,"sha256":"abc"}}}},"signature":"ejXfgoGkkNoNjAlNYBPrZqZlu3bR7gdphf+9GVIjGZx27iCwRFf6g3lkQkCkyDsXMqbY6490wIJJzzrP24krCg=="})manifest";

static std::string ToHex(const unsigned char *bytes, std::size_t size)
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

static void testKeyringVerify()
{
    using fns::updater::KeyPurpose;

    // 测试 keyring：清单用途登记测试公钥；Appcast 用途登记第二把公钥。
    // 这样清单只能由 Manifest 密钥验过，Appcast 密钥不能冒充。
    fns::updater::Keyring keyring;
    keyring.add({"2026-11", KeyPurpose::Manifest, ToHex(kTestPublicKey, 32)});
    keyring.add({"sparkle-test", KeyPurpose::Appcast, ToHex(kSecondPublicKey, 32)});
    CHECK_EQ(keyring.size(), std::size_t(2));

    std::string error;
    CHECK(mote::verifyUpdateManifestSignatureWithKeyring(kSignedManifest, keyring, &error));
    CHECK(error.empty());

    // 清单 key_id 用 sparkle-test：Manifest 用途下没有该 key_id → 拒绝
    CHECK(!mote::verifyUpdateManifestSignatureWithKeyring(kSecondSignedManifest, keyring,
                                                          &error));
    CHECK_EQ(error, std::string("更新清单的签名密钥不在客户端信任列表中"));

    // 篡改任一字段都失败
    std::string tampered = kSignedManifest;
    const std::size_t versionPos = tampered.find("\"1.0.1\"");
    CHECK(versionPos != std::string::npos);
    if (versionPos != std::string::npos)
        tampered.replace(versionPos, 7, "\"9.9.9\"");
    CHECK(!mote::verifyUpdateManifestSignatureWithKeyring(tampered, keyring, &error));
    CHECK_EQ(error,
             std::string("更新清单签名验证失败（公钥不匹配或清单被改动）"));

    // 缺 signature / 非 64 字节 / 非 JSON 都给出对应中文原因
    CHECK(!mote::verifyUpdateManifestSignatureWithKeyring(R"({"a":1})", keyring, &error));
    CHECK_EQ(error, std::string("更新清单缺少 signature"));
    CHECK(!mote::verifyUpdateManifestSignatureWithKeyring(
        R"({"a":1,"signature":"AAAA"})", keyring, &error));
    CHECK_EQ(error, std::string("更新清单的 signature 不是 64 字节 Ed25519 签名"));
    CHECK(!mote::verifyUpdateManifestSignatureWithKeyring("junk", keyring, &error));
    CHECK_EQ(error, std::string("更新清单不是合法的 JSON 对象"));
}

static void testProductionKeyring()
{
    using fns::updater::KeyPurpose;

    // 生产 keyring：只登记清单密钥；Fenestra 壳没有 appcast/Sparkle 密钥。
    const fns::updater::Keyring keyring = mote::makeUpdateKeyring();
    CHECK_EQ(keyring.size(), std::size_t(1));

    const auto manifest = keyring.select(KeyPurpose::Manifest, mote::kManifestKeyId);
    CHECK(manifest.has_value());
    if (manifest) {
        CHECK_EQ(manifest->public_key_hex,
                 ToHex(mote::kUpdateManifestPublicKey,
                       sizeof(mote::kUpdateManifestPublicKey)));
    }

    // 用途隔离：Manifest 用途下没有 appcast 密钥，Appcast 用途为空。
    CHECK(!keyring.select(KeyPurpose::Manifest, "sparkle").has_value());
    CHECK(!keyring.select(KeyPurpose::Appcast, mote::kManifestKeyId).has_value());

    // 生产密钥与测试向量的密钥不同：测试签名必须验不过（key_id 相同也不放行）。
    std::string error;
    CHECK(!mote::verifyUpdateManifestSignatureWithKeyring(kSignedManifest, keyring, &error));
    CHECK_EQ(error,
             std::string("更新清单签名验证失败（公钥不匹配或清单被改动）"));

    CHECK_EQ(mote::makeUpdateKeyring().size(), std::size_t(1));
}

static void testEnvelopeKeyring()
{
    std::ifstream in(MOTE_ENVELOPE_VECTORS, std::ios::binary);
    CHECK(in.good());
    const std::string vectorText((std::istreambuf_iterator<char>(in)),
                                  std::istreambuf_iterator<char>());
    mote::JsonValue vectors;
    CHECK(mote::parseJson(vectorText, vectors));
    const mote::JsonValue *envelope = vectors.find("envelope");
    const mote::JsonValue *payload = vectors.find("payload");
    CHECK(envelope && payload);
    if (!envelope || !payload)
        return;
    const mote::JsonValue *payloadB64 = envelope->find("payload");
    const mote::JsonValue *signatureB64 = envelope->find("signature");
    const mote::JsonValue *keyId = envelope->find("key_id");
    CHECK(payloadB64 && signatureB64 && keyId);
    if (!payloadB64 || !signatureB64 || !keyId)
        return;

    fns::updater::Keyring keyring;
    keyring.add({"2026-11", fns::updater::KeyPurpose::Manifest,
                 ToHex(kTestPublicKey, 32)});
    std::string text = "{\"payload\":" + mote::quoteJson(payloadB64->asString())
        + ",\"signature\":" + mote::quoteJson(signatureB64->asString())
        + ",\"key_id\":" + mote::quoteJson(keyId->asString()) + "}";
    std::string error;
    mote::VerifiedUpdateManifest verified;
    CHECK(mote::verifyAndExtractUpdateManifestWithKeyring(text, keyring, &verified, &error));
    CHECK_EQ(error, std::string());
    CHECK(verified.format == mote::UpdateManifestFormat::SignedEnvelope);
    CHECK_EQ(verified.payload, payload->asString());

    // 外层 key_id 被改：keyring 找不到密钥，不能退回“唯一密钥”或旧正文 key_id。
    std::string wrongKeyId = text;
    const std::string oldId = "\"key_id\":\"2026-11\"";
    const std::string newId = "\"key_id\":\"missing-key\"";
    const std::size_t pos = wrongKeyId.find(oldId);
    CHECK(pos != std::string::npos);
    if (pos != std::string::npos)
        wrongKeyId.replace(pos, oldId.size(), newId);
    CHECK(!mote::verifyAndExtractUpdateManifestWithKeyring(wrongKeyId, keyring,
                                                           &verified, &error));
    CHECK_EQ(error, std::string("更新清单的签名密钥不在客户端信任列表中"));

    // 信封缺 key_id：协议层直接拒绝，不进入 keyring 选钥。
    std::string noKeyId = "{\"payload\":" + mote::quoteJson(payloadB64->asString())
        + ",\"signature\":" + mote::quoteJson(signatureB64->asString()) + "}";
    CHECK(!mote::verifyAndExtractUpdateManifestWithKeyring(noKeyId, keyring,
                                                           &verified, &error));
    CHECK(error.find("key_id") != std::string::npos);

    // 旧 v2 缺 key_id 且 Manifest 用途有多把密钥：保留歧义保护，不得任选一把。
    fns::updater::Keyring ambiguous;
    ambiguous.add({"2026-11", fns::updater::KeyPurpose::Manifest,
                   ToHex(kTestPublicKey, 32)});
    ambiguous.add({"other", fns::updater::KeyPurpose::Manifest,
                   ToHex(kSecondPublicKey, 32)});
    std::string oldNoKeyId = kSignedManifest;
    const std::size_t keyPos = oldNoKeyId.find("\"key_id\": \"2026-11\",");
    CHECK(keyPos != std::string::npos);
    if (keyPos != std::string::npos)
        oldNoKeyId.erase(keyPos, std::strlen("\"key_id\": \"2026-11\","));
    CHECK(!mote::verifyAndExtractUpdateManifestWithKeyring(oldNoKeyId, ambiguous,
                                                           &verified, &error));
    CHECK_EQ(error, std::string("更新清单未提供 key_id，无法唯一确定签名密钥"));
}

int main()
{
    testKeyringVerify();
    testProductionKeyring();
    testEnvelopeKeyring();

    if (gFailures == 0) {
        std::printf("update_fenestra 单测通过：%d 项断言\n", gChecks);
        return 0;
    }
    std::fprintf(stderr, "update_fenestra 单测失败：%d/%d\n", gFailures, gChecks);
    return 1;
}
