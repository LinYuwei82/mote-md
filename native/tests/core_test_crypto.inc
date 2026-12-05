// ---- Ed25519 验签：与 tools/release/manifest_v2.py 交叉验证 ----
// 测试密钥 = RFC 8032 自检种子（manifest_v2.py 的 _SELFTEST_SEED），
// 签名与 canonical bytes 由 manifest_v2.py 生成，客户端实现必须逐字节复现。

static const unsigned char kTestPublicKey[32] = {
    0xd7, 0x5a, 0x98, 0x01, 0x82, 0xb1, 0x0a, 0xb7, 0xd5, 0x4b, 0xfe, 0xd3,
    0xc9, 0x64, 0x07, 0x3a, 0x0e, 0xe1, 0x72, 0xf3, 0xda, 0xa6, 0x23, 0x25,
    0xaf, 0x02, 0x1a, 0x68, 0xf7, 0x07, 0x51, 0x1a,
};

// 手工构造的清单：覆盖键排序、整数、浮点（2.5/0.1）、布尔、null、中文原样
// UTF-8（ensure_ascii=False）、引号/反斜杠/制表符转义、未知顶层字段。
static const char kCraftedManifest[] = R"ctx({
  "channel": "beta",
  "key_id": "2026-11",
  "manifest_version": 2,
  "platforms": {
    "macos": {
      "artifacts": {
        "dmg": {
          "sha256": "6f6f9fbd61145aca92be509d6595ce376d88746790b714ca1a22d9a9b889e11a",
          "size": 1794986,
          "url": "https://dl.xiaotu.online/mote/mote-1.0.1-macos-arm64.dmg"
        }
      },
      "build": 0,
      "min_os": "14.0",
      "version": "1.0.1"
    },
    "windows": {
      "artifacts": {
        "portable": {
          "sha256": "8fdcb41338deb9385308537a9ec4434a11b13bf250bf81f43c0817c804cf0dcc",
          "size": 702247,
          "url": "https://dl.xiaotu.online/mote/mote-1.0.2-win64-portable.zip"
        },
        "setup": {
          "sha256": "9b9c18c6a21f5d4b44bb804aa6a8f683f95035f6018cb35ee27918fe48b2ac16",
          "size": 2655925,
          "url": "https://dl.xiaotu.online/mote/mote-1.0.2-win64-setup.exe"
        }
      },
      "build": 202611180530,
      "min_os": "10.0",
      "version": "1.0.2"
    }
  },
  "product": "mote",
  "release_note": "中文\"引号\"与\\反斜杠\t制表符",
  "signature": "OlDWDKcjWiqqXMAsL+5ORzRx9PyfCX1MCh77p3Q/fstX3+g0qEXcgJnWdeMgln+oKd0qGNLkMHQZnnQIzhK3BA==",
  "unknown_top": {
    "aa": -3,
    "mm": [
      true,
      false,
      null,
      2.5,
      0.1
    ],
    "zz": 1
  },
  "updated_at": "2026-11-18T04:48:54Z"
})ctx";

// 上面 kCraftedManifest 去掉 signature 后的 canonical bytes（Python 产出）
static const char kExpectedCanonical[] = R"ctx({"channel":"beta","key_id":"2026-11","manifest_version":2,"platforms":{"macos":{"artifacts":{"dmg":{"sha256":"6f6f9fbd61145aca92be509d6595ce376d88746790b714ca1a22d9a9b889e11a","size":1794986,"url":"https://dl.xiaotu.online/mote/mote-1.0.1-macos-arm64.dmg"}},"build":0,"min_os":"14.0","version":"1.0.1"},"windows":{"artifacts":{"portable":{"sha256":"8fdcb41338deb9385308537a9ec4434a11b13bf250bf81f43c0817c804cf0dcc","size":702247,"url":"https://dl.xiaotu.online/mote/mote-1.0.2-win64-portable.zip"},"setup":{"sha256":"9b9c18c6a21f5d4b44bb804aa6a8f683f95035f6018cb35ee27918fe48b2ac16","size":2655925,"url":"https://dl.xiaotu.online/mote/mote-1.0.2-win64-setup.exe"}},"build":202611180530,"min_os":"10.0","version":"1.0.2"}},"product":"mote","release_note":"中文\"引号\"与\\反斜杠\t制表符","unknown_top":{"aa":-3,"mm":[true,false,null,2.5,0.1],"zz":1},"updated_at":"2026-11-18T04:48:54Z"})ctx";

// manifest_v2.py generate（macos + windows --prev 合并后重签）产出的完整清单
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

// 第二把密钥（模拟 SPARKLE_KEY / appcast 签名密钥）签出的同一版清单。
// 用途：锁死「清单密钥与 Sparkle 密钥不可互换」——用错公钥必须验签失败，
// 不能因为两份清单字段相似就误放行。种子 = 32 字节 0x42，仅测试使用。
static const unsigned char kSecondPublicKey[32] = {
    0x21, 0x52, 0xf8, 0xd1, 0x9b, 0x79, 0x1d, 0x24, 0x45, 0x32, 0x42, 0xe1,
    0x5f, 0x2e, 0xab, 0x6c, 0xb7, 0xcf, 0xfa, 0x7b, 0x6a, 0x5e, 0xd3, 0x00,
    0x97, 0x96, 0x0e, 0x06, 0x98, 0x81, 0xdb, 0x12,
};

static const char kSecondSignedManifest[] = R"manifest({"manifest_version":2,"product":"mote","channel":"stable","key_id":"sparkle-test","updated_at":"2026-11-18T04:48:54Z","platforms":{"macos":{"version":"1.0.1","build":0,"min_os":"14.0","artifacts":{"dmg":{"url":"https://example.test/mote.dmg","size":14,"sha256":"abc"}}}},"signature":"ejXfgoGkkNoNjAlNYBPrZqZlu3bR7gdphf+9GVIjGZx27iCwRFf6g3lkQkCkyDsXMqbY6490wIJJzzrP24krCg=="})manifest";

// Sparkle 2 的 SUPublicEDKey（native/CMakeLists.txt 的 MOTE_SPARKLE_PUBKEY 默认值）。
static const char kSparklePublicKeyBase64[] =
    "HgCDvW0MQ32HFguQ/jW5fVtQh74lBsXMsyfo0sRLH1Y=";

static void testVerifySignature()
{
    std::string error;

    // canonical bytes 必须与 Python json.dumps(sort_keys=True, separators=(",",":"),
    // ensure_ascii=False) 逐字节一致
    std::string canonical;
    CHECK(mote::canonicalUpdateManifestBytes(kCraftedManifest, &canonical, &error));
    CHECK_EQ(canonical, std::string(kExpectedCanonical));

    // 签名验证通过（craft 向量 + manifest_v2.py 产出的两平台清单）
    CHECK(mote::verifyUpdateManifestSignature(kCraftedManifest, kTestPublicKey, &error));
    CHECK(mote::verifyUpdateManifestSignature(kSignedManifest, kTestPublicKey, &error));

    // 双密钥：第二把密钥签的清单只能用第二把公钥验过；两把密钥不可互换
    CHECK(mote::verifyUpdateManifestSignature(kSecondSignedManifest, kSecondPublicKey, &error));
    CHECK(!mote::verifyUpdateManifestSignature(kSecondSignedManifest, kTestPublicKey, &error));
    CHECK(!mote::verifyUpdateManifestSignature(kSignedManifest, kSecondPublicKey, &error));

    // 生产清单密钥与 Sparkle SUPublicEDKey 是两把独立密钥（字节不同、均为 32 字节）
    const std::vector<std::uint8_t> sparkleKey = mote::base64Decode(kSparklePublicKeyBase64);
    CHECK_EQ(sparkleKey.size(), static_cast<size_t>(32));
    CHECK(std::memcmp(sparkleKey.data(), mote::kUpdateManifestPublicKey, 32) != 0);

    // 篡改清单任一值都失败
    std::string tampered = kSignedManifest;
    const size_t versionPos = tampered.find("\"1.0.1\"");
    CHECK(versionPos != std::string::npos);
    if (versionPos != std::string::npos)
        tampered.replace(versionPos, 7, "\"9.9.9\"");
    CHECK(!mote::verifyUpdateManifestSignature(tampered, kTestPublicKey, &error));
    CHECK_EQ(error, std::string("更新清单签名验证失败（公钥不匹配或清单被改动）"));

    // 错误公钥
    unsigned char wrongKey[32];
    std::memcpy(wrongKey, kTestPublicKey, sizeof(wrongKey));
    wrongKey[0] ^= 1;
    CHECK(!mote::verifyUpdateManifestSignature(kSignedManifest, wrongKey, &error));

    // 缺 signature / signature 长度不对 / 非 JSON / 非 JSON 对象
    CHECK(!mote::verifyUpdateManifestSignature(R"({"a":1})", kTestPublicKey, &error));
    CHECK_EQ(error, std::string("更新清单缺少 signature"));
    CHECK(!mote::verifyUpdateManifestSignature(R"({"a":1,"signature":"AAAA"})", kTestPublicKey,
                                               &error));
    CHECK_EQ(error, std::string("更新清单的 signature 不是 64 字节 Ed25519 签名"));
    CHECK(!mote::verifyUpdateManifestSignature("junk", kTestPublicKey, &error));
    CHECK_EQ(error, std::string("更新清单不是合法的 JSON 对象"));
    CHECK(!mote::verifyUpdateManifestSignature("[1,2]", kTestPublicKey, &error));
    CHECK(!mote::canonicalUpdateManifestBytes("[1,2]", &canonical, &error));

    // 生产 trust anchor 是 32 字节（Ed25519 公钥固定长度，编译期约束）
    static_assert(sizeof(mote::kUpdateManifestPublicKey) == 32,
                  "kUpdateManifestPublicKey must be 32 bytes");
}

static void testSignedEnvelope()
{
#ifdef MOTE_ENVELOPE_VECTORS
    const std::string vectorText = readTestTextFile(MOTE_ENVELOPE_VECTORS);
    CHECK(!vectorText.empty());
    mote::JsonValue vectors;
    CHECK(mote::parseJson(vectorText, vectors));
    const JsonValue *envelope = vectors.find("envelope");
    const JsonValue *payload = vectors.find("payload");
    CHECK(envelope && payload);
    if (!envelope || !payload)
        return;
    const JsonValue *payloadB64 = envelope->find("payload");
    const JsonValue *signatureB64 = envelope->find("signature");
    const JsonValue *keyId = envelope->find("key_id");
    CHECK(payloadB64 && signatureB64 && keyId);
    if (!payloadB64 || !signatureB64 || !keyId)
        return;

    auto makeEnvelope = [](const std::string &p, const std::string &s,
                           const std::string &k) {
        return "{\"payload\":" + mote::quoteJson(p)
            + ",\"signature\":" + mote::quoteJson(s)
            + ",\"key_id\":" + mote::quoteJson(k) + "}";
    };
    const std::string envelopeText = makeEnvelope(
        payloadB64->asString(), signatureB64->asString(), keyId->asString());
    std::string error;
    mote::VerifiedUpdateManifest verified;
    CHECK(mote::verifyAndExtractUpdateManifest(envelopeText, kTestPublicKey, &verified, &error));
    CHECK(error.empty());
    CHECK(verified.format == mote::UpdateManifestFormat::SignedEnvelope);
    CHECK_EQ(verified.payload, payload->asString());
    CHECK(verified.payload.find("\"signature\"") == std::string::npos);

    // 旧 v2 仍输出同一份 canonical payload，且格式标记不变。
    mote::VerifiedUpdateManifest oldVerified;
    CHECK(mote::verifyAndExtractUpdateManifest(kSignedManifest, kTestPublicKey,
                                               &oldVerified, &error));
    CHECK(oldVerified.format == mote::UpdateManifestFormat::V2Json);
    std::string expectedCanonical;
    CHECK(mote::canonicalUpdateManifestBytes(kSignedManifest, &expectedCanonical, &error));
    CHECK_EQ(oldVerified.payload, expectedCanonical);

    const std::string wrongPayload = [&] {
        std::string value = payloadB64->asString();
        value[0] = value[0] == 'A' ? 'B' : 'A';
        return value;
    }();
    CHECK(!mote::verifyAndExtractUpdateManifest(
        makeEnvelope(wrongPayload, signatureB64->asString(), keyId->asString()),
        kTestPublicKey, &verified, &error));
    CHECK(!mote::verifyAndExtractUpdateManifest(envelopeText, kTestPublicKey, &verified,
                                                 &error, "another-key"));
    CHECK(error.find("key_id") != std::string::npos);
    CHECK(!mote::verifyAndExtractUpdateManifest(
        makeEnvelope(payloadB64->asString(), "AAAA", keyId->asString()),
        kTestPublicKey, &verified, &error));
    CHECK(!mote::verifyAndExtractUpdateManifest(
        makeEnvelope("!!!=", signatureB64->asString(), keyId->asString()),
        kTestPublicKey, &verified, &error));
    CHECK(!mote::verifyAndExtractUpdateManifest(
        R"({"signature":"AAAA","key_id":"2026-11"})", kTestPublicKey, &verified, &error));
    CHECK(!mote::verifyAndExtractUpdateManifest("junk", kTestPublicKey, &verified, &error));

    unsigned char wrongKey[32];
    std::memcpy(wrongKey, kTestPublicKey, sizeof(wrongKey));
    wrongKey[0] ^= 1;
    CHECK(!mote::verifyAndExtractUpdateManifest(envelopeText, wrongKey, &verified, &error));
#endif
}
