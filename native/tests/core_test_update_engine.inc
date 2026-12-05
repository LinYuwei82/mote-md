// ---- UpdateEngine 编排层 ----
// 状态机唯一份：这里锁死两端共同口径（验签顺序、节流、并发防重、跳过规则、文案）。

#include "mote/update_engine.h"

#include <map>

namespace {

struct FakeFetcher : mote::ManifestFetcher {
    std::vector<std::string> urls;
    mote::ManifestFetcher::Callback pending;
    std::vector<mote::ManifestFetcher::Callback> callbacks;
    void asyncGet(const std::string &url, Callback done) override
    {
        urls.push_back(url);
        pending = done;
        callbacks.push_back(std::move(done));
    }
    void respond(int status, const std::string &body, const std::string &error = std::string())
    {
        auto cb = std::move(pending);
        pending = nullptr;
        if (cb)
            cb(status, body, error);
    }
};

struct FakeStore : mote::SettingsStore {
    std::map<std::string, std::string> values;
    std::string newId = "abc123";
    std::string getString(const std::string &key) override
    {
        auto it = values.find(key);
        return it == values.end() ? std::string() : it->second;
    }
    void setString(const std::string &key, const std::string &value) override
    {
        values[key] = value;
    }
    void clearString(const std::string &key) override { values.erase(key); }
    std::string newInstallId() override { return newId; }
};

struct FakeUi : mote::UpdateUi {
    std::vector<std::pair<std::string, std::string>> alerts;
    std::vector<mote::PromptSpec> prompts;
    Choice nextChoice = Choice::Install;
    void showAlert(const std::string &title, const std::string &body) override
    {
        alerts.emplace_back(title, body);
    }
    Choice showPrompt(const mote::PromptSpec &spec) override
    {
        prompts.push_back(spec);
        return nextChoice;
    }
};

struct FakeInstaller : mote::PlatformInstaller {
    bool allow = true;
    std::string preTitle, preBody;
    int installs = 0;
    std::string lastManifestText;
    bool preflight(std::string *title, std::string *body) override
    {
        *title = preTitle;
        *body = preBody;
        return allow;
    }
    long long preferredArtifactSize(const mote::UpdateManifest &manifest) override
    {
        return manifest.dmg.size;
    }
    void install(const mote::UpdateManifest &, const std::string &text) override
    {
        ++installs;
        lastManifestText = text;
    }
};

mote::UpdateEngineConfig engineConfig()
{
    mote::UpdateEngineConfig config;
    config.platform = mote::UpdatePlatform::Macos;
    config.manifest_url = "https://example.test/manifest.json";
    config.current_version = "1.0.25";
    config.current_os = "15.0";
    config.os_label = "macOS";
    config.current_build = 0;
    config.install_note = "安装过程会退出并重新打开 Mote。";
    return config;
}

// 构造 macos 平台段清单：版本、大小、可选字段（extra 注入 macos 段内）
std::string makeManifest(const std::string &version, long long size = 3670016,
                         const std::string &extra = std::string())
{
    std::string json = R"({"updated_at":"2026-11-26T00:00:00Z","platforms":{"macos":{"version":")"
        + version + R"(")";
    if (!extra.empty())
        json += "," + extra;
    json += R"(,"notes_url":"https://example.test/notes","artifacts":{"dmg":{"url":"https://example.test/a.dmg","size":)"
        + std::to_string(size) + R"(}}}}})";
    return json;
}

mote::UpdateEngine makeEngine(FakeFetcher &fetcher, FakeStore &store, FakeUi &ui,
                              FakeInstaller &installer, bool verifyOk = true)
{
    auto config = engineConfig();
    config.verifier = [verifyOk](const std::string &text,
                                 mote::VerifiedUpdateManifest *verified,
                                 std::string *error) {
        if (!verifyOk) {
            if (error)
                *error = "signature mismatch";
            return false;
        }
        // 测试 body 本身就是未签名的 v2 业务 JSON；模拟已验证 payload。
        verified->format = mote::UpdateManifestFormat::V2Json;
        verified->payload = text;
        return true;
    };
    return mote::UpdateEngine(std::move(config), fetcher, store, ui, installer, nullptr);
}

} // namespace

#include "core_test_update_engine_scenarios.inc"

static void testUpdateEngine()
{
    testUpdateEngineSignatureFailure();
    testUpdateEngineNetworkFallback();
    testUpdateEngineThrottle();
    testUpdateEngineConcurrentGuard();
    testUpdateEngineSkippedVersion();
    testUpdateEngineMandatoryUpdate();
    testUpdateEnginePromptContent();
    testUpdateEnginePromptWithoutNotes();
    testUpdateEnginePreflightBlock();
    testUpdateEngineCompatibilityAndRollout();
    testUpdateEngineFormatSize();
}

static std::string loadSignedEnvelopeVector()
{
#ifdef MOTE_ENVELOPE_VECTORS
    const std::string vectorText = readTestTextFile(MOTE_ENVELOPE_VECTORS);
    mote::JsonValue vectors;
    if (vectorText.empty() || !mote::parseJson(vectorText, vectors))
        return {};
    const mote::JsonValue *envelope = vectors.find("envelope");
    if (!envelope)
        return {};
    const mote::JsonValue *payload = envelope->find("payload");
    const mote::JsonValue *signature = envelope->find("signature");
    const mote::JsonValue *keyId = envelope->find("key_id");
    if (!payload || !signature || !keyId)
        return {};
    return "{\"payload\":" + mote::quoteJson(payload->asString())
        + ",\"signature\":" + mote::quoteJson(signature->asString())
        + ",\"key_id\":" + mote::quoteJson(keyId->asString()) + "}";
#else
    return {};
#endif
}
