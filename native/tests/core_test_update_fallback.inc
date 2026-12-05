// 信封 → 旧清单回退矩阵。每个场景独立构造引擎，避免请求代次相互污染。

static void testFallbackTransportFailures(const std::string &envelopeUrl,
                                          const std::string &legacyUrl,
                                          const std::string &good)
{
    struct TransportCase { int status; std::string body; std::string error; };
    const std::vector<TransportCase> cases = {
        {0, "", "timeout"}, {500, "", ""}, {404, "", ""}, {200, "", ""},
    };
    for (const auto &c : cases) {
        FakeFetcher fetcher; FakeStore store; FakeUi ui; FakeInstaller installer;
        auto engine = makeEngine(fetcher, store, ui, installer);
        int completions = 0;
        engine.set_completion([&] { ++completions; });
        engine.checkNow(1000);
        CHECK_EQ(fetcher.urls.size(), std::size_t(1));
        CHECK_EQ(fetcher.urls[0], envelopeUrl);
        fetcher.respond(c.status, c.body, c.error);
        CHECK(engine.isChecking());
        CHECK_EQ(fetcher.urls.size(), std::size_t(2));
        CHECK_EQ(fetcher.urls[1], legacyUrl);
        fetcher.respond(200, good);
        CHECK(!engine.isChecking());
        CHECK_EQ(completions, 1);
        CHECK(store.getString(mote::update_keys::kLastCheckAt) != "");
        CHECK_EQ(fetcher.urls.size(), std::size_t(2));
    }
}

static void testFallbackRejectsBadEnvelopeBodies()
{
    const std::vector<std::string> badBodies = {
        "not json",
        "{\"payload\":\"!!!=\",\"signature\":\"AAAA\",\"key_id\":\"k\"}",
        "{\"payload\":\"e30=\",\"signature\":\"AAAA\",\"key_id\":\"k\"}",
    };
    for (const auto &bad : badBodies) {
        FakeFetcher fetcher; FakeStore store; FakeUi ui; FakeInstaller installer;
        auto engine = makeEngine(fetcher, store, ui, installer);
        engine.checkNow(1000);
        fetcher.respond(200, bad);
        CHECK(!engine.isChecking());
        CHECK_EQ(fetcher.urls.size(), std::size_t(1));
        CHECK_EQ(ui.alerts.size(), std::size_t(1));
    }
}

static void testFallbackAcceptsValidEnvelope()
{
    FakeFetcher fetcher; FakeStore store; FakeUi ui; FakeInstaller installer;
    mote::UpdateEngineConfig config = engineConfig();
    config.current_version = "1.0.0";
    std::vector<std::string> seenPayloads;
    config.verifier = [&](const std::string &text, mote::VerifiedUpdateManifest *verified,
                         std::string *) {
        verified->format = mote::UpdateManifestFormat::SignedEnvelope;
        verified->payload = makeManifest("9.9.9");
        seenPayloads.push_back(text);
        return true;
    };
    mote::UpdateEngine engine(std::move(config), fetcher, store, ui, installer, nullptr);
    ui.nextChoice = mote::UpdateUi::Choice::Install;
    engine.checkNow(1000);
    const std::string envelope = "{\"payload\":\"e30=\",\"signature\":\"c2ln\"}";
    fetcher.respond(200, envelope);
    CHECK_EQ(fetcher.urls.size(), std::size_t(1));
    CHECK_EQ(seenPayloads.size(), std::size_t(1));
    CHECK_EQ(installer.installs, 1);
    CHECK_EQ(installer.lastManifestText, envelope);
}

static void configureSignedVectorEngine(mote::UpdateEngineConfig &config)
{
    config = engineConfig();
    config.current_version = "1.0.0";
    // 编译期公钥是生产 key；这里注入同一真实验签函数和固定测试公钥。
    config.verifier = [](const std::string &text, mote::VerifiedUpdateManifest *verified,
                         std::string *error) {
        return mote::verifyAndExtractUpdateManifest(text, kTestPublicKey, verified, error);
    };
}

static void testFallbackVerifiesSignedVector()
{
    FakeFetcher fetcher; FakeStore store; FakeUi ui; FakeInstaller installer;
    mote::UpdateEngineConfig config;
    configureSignedVectorEngine(config);
    mote::UpdateEngine engine(config, fetcher, store, ui, installer, nullptr);
    engine.checkNow(1000);
    const std::string signedEnvelope = loadSignedEnvelopeVector();
    CHECK(!signedEnvelope.empty());
    fetcher.respond(200, signedEnvelope);
    CHECK(!engine.isChecking());
    CHECK_EQ(ui.prompts.size(), std::size_t(1));
    CHECK(ui.prompts[0].title.find("1.0.9") != std::string::npos);
    CHECK_EQ(fetcher.urls.size(), std::size_t(1));
    CHECK_EQ(installer.installs, 1);
    CHECK_EQ(installer.lastManifestText, signedEnvelope);
}

static void testFallbackRejectsInvalidSignedPayload()
{
    // payload="{}" 的标准 Base64；签名对应公开 RFC 测试种子与 kTestPublicKey。
    const std::string payloadB64 = "e30=";
    const std::string signatureB64 =
        "tvQTIjfi/SekXO0NN9bfW8vQf2QEJ6/c3lpNqhqh925/94JNpY3yy7ATshfjpVEEkcLk19TfIQoIMGSOb9z6Cw==";
    const std::string envelope = "{\"payload\":" + mote::quoteJson(payloadB64)
        + ",\"signature\":" + mote::quoteJson(signatureB64)
        + ",\"key_id\":\"2026-11\"}";
    FakeFetcher fetcher; FakeStore store; FakeUi ui; FakeInstaller installer;
    mote::UpdateEngineConfig config;
    configureSignedVectorEngine(config);
    mote::UpdateEngine engine(config, fetcher, store, ui, installer, nullptr);
    engine.checkNow(1000);
    fetcher.respond(200, envelope);
    CHECK(!engine.isChecking());
    CHECK_EQ(fetcher.urls.size(), std::size_t(1));
    CHECK_EQ(ui.prompts.size(), std::size_t(0));
    CHECK_EQ(installer.installs, 0);
}

static void testFallbackDerivesLocalUrls(const std::string &good)
{
    FakeFetcher fetcher; FakeStore store; FakeUi ui; FakeInstaller installer;
    mote::UpdateEngineConfig config = engineConfig();
    const std::string localUrl = "http://127.0.0.1:8765/manifest?channel=stable";
    config.manifest_url = localUrl;
    mote::UpdateEngine engine(std::move(config), fetcher, store, ui, installer, nullptr);
    engine.checkNow(1000);
    CHECK_EQ(fetcher.urls[0], "http://127.0.0.1:8765/manifest.sig?channel=stable");
    fetcher.respond(404, "");
    CHECK_EQ(fetcher.urls[1], localUrl);
    fetcher.respond(200, good);
}

static void testFallbackIgnoresStaleCallbacks(const std::string &envelopeUrl,
                                              const std::string &legacyUrl,
                                              const std::string &good)
{
    FakeFetcher fetcher; FakeStore store; FakeUi ui; FakeInstaller installer;
    mote::UpdateEngineConfig config = engineConfig();
    config.manifest_url = envelopeUrl + "?channel=stable#ignored";
    mote::UpdateEngine engine(std::move(config), fetcher, store, ui, installer, nullptr);
    engine.checkNow(1000);
    fetcher.respond(404, "");
    CHECK_EQ(fetcher.urls.size(), std::size_t(2));
    CHECK_EQ(fetcher.urls[1], legacyUrl + "?channel=stable#ignored");
    // 旧信封请求的迟到回调带旧 request id，不能完成或干扰回退。
    CHECK_EQ(fetcher.callbacks.size(), std::size_t(2));
    fetcher.callbacks[0](200, good, "");
    CHECK(engine.isChecking());
    CHECK_EQ(fetcher.urls.size(), std::size_t(2));
    fetcher.respond(200, good);
    fetcher.callbacks[0](200, makeManifest("9.9.9"), "");
    CHECK(!engine.isChecking());
    CHECK_EQ(fetcher.urls.size(), std::size_t(2));
}

static void testUpdateEnvelopeFallback()
{
    const std::string envelopeUrl = "https://example.test/manifest.sig";
    const std::string legacyUrl = "https://example.test/manifest.json";
    const std::string good = makeManifest("1.0.25");
    testFallbackTransportFailures(envelopeUrl, legacyUrl, good);
    testFallbackRejectsBadEnvelopeBodies();
    testFallbackAcceptsValidEnvelope();
    testFallbackVerifiesSignedVector();
    testFallbackRejectsInvalidSignedPayload();
    testFallbackDerivesLocalUrls(good);
    testFallbackIgnoresStaleCallbacks(envelopeUrl, legacyUrl, good);
}
