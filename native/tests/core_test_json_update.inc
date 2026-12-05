static void testJson()
{
    JsonValue value;
    CHECK(mote::parseJson(
        R"({"type":"save","text":"a\nb","n":3,"ok":true,"arr":[1,2],"o":{"k":"中"}})", value));
    CHECK(value.isObject());
    CHECK_EQ(value.stringAt("type"), std::string("save"));
    CHECK_EQ(value.stringAt("text"), std::string("a\nb"));
    CHECK_EQ(value.numberAt("n"), 3.0);
    CHECK(value.boolAt("ok"));
    const JsonValue *array = value.find("arr");
    CHECK(array && array->isArray() && array->asArray().size() == 2);
    const JsonValue *object = value.find("o");
    CHECK(object && object->stringAt("k") == "中");
    CHECK_EQ(value.stringAt("missing", "fallback"), std::string("fallback"));

    // \u 转义与代理对
    JsonValue unicode;
    CHECK(mote::parseJson("\"\\u4e2d\\ud83d\\ude00\"", unicode));
    CHECK_EQ(unicode.asString(), std::string("中😀"));

    JsonValue broken;
    CHECK(!mote::parseJson("{", broken));
    CHECK(!mote::parseJson(R"({"a":1} x)", broken));
    CHECK(!mote::parseJson("tru", broken));
    CHECK(!mote::parseJson("", broken));

    CHECK_EQ(mote::quoteJson("a\"b\nc\\d"), std::string(R"("a\"b\nc\\d")"));
}

static void testUpdate()
{
    using mote::UpdateDecision;
    using mote::UpdateManifest;
    using mote::UpdatePlatform;

    // macOS 平台段：完整清单，未知字段、未知 artifacts key 与另一平台一并忽略
    UpdateManifest manifest;
    std::string error;
    CHECK(mote::parseUpdateManifest(
        R"json({"manifest_version":2,"product":"mote","channel":"stable",
                "updated_at":"2026-11-18T04:48:54Z","unknown_top":{"x":1},
                "platforms":{
                  "macos":{"version":"1.0.1","build":0,"min_os":"14.0","unknown":true,
                           "notes_url":"https://dl.xiaotu.online/mote/release-notes-1.0.1.html",
                           "artifacts":{"dmg":{"url":"https://dl.xiaotu.online/mote/mote-1.0.1-macos-arm64.dmg",
                                               "size":1794986,"sha256":"abc"},
                                        "zip":{"url":"https://dl.xiaotu.online/mote/mote-1.0.1-macos-arm64.zip",
                                               "size":1790000,"sha256":"zip-sha"},
                                        "future":{"url":"https://dl.xiaotu.online/mote/ignored"}}},
                  "windows":{"version":"1.0.2","build":202611180530,"min_os":"10.0",
                             "artifacts":{"setup":{"url":"https://dl.xiaotu.online/mote/mote-1.0.2-win64-setup.exe",
                                                   "size":2655925,"sha256":"def"}}}}})json",
        UpdatePlatform::Macos, manifest, &error));
    CHECK_EQ(manifest.updated_at, std::string("2026-11-18T04:48:54Z"));
    CHECK_EQ(manifest.version, std::string("1.0.1"));
    CHECK_EQ(manifest.build, 0LL);
    CHECK_EQ(manifest.min_os, std::string("14.0"));
    CHECK_EQ(manifest.notes_url,
             std::string("https://dl.xiaotu.online/mote/release-notes-1.0.1.html"));
    CHECK_EQ(manifest.dmg.url,
             std::string("https://dl.xiaotu.online/mote/mote-1.0.1-macos-arm64.dmg"));
    CHECK_EQ(manifest.dmg.size, 1794986LL);
    CHECK_EQ(manifest.dmg.sha256, std::string("abc"));
    CHECK_EQ(manifest.macos_zip.url,
             std::string("https://dl.xiaotu.online/mote/mote-1.0.1-macos-arm64.zip"));
    CHECK_EQ(manifest.macos_zip.size, 1790000LL);
    CHECK_EQ(manifest.macos_zip.sha256, std::string("zip-sha"));
    CHECK(manifest.setup.url.empty());
    CHECK(manifest.portable.url.empty());

    // Windows 平台段：setup 与 portable 同时给出，各取所需
    CHECK(mote::parseUpdateManifest(
        R"json({"updated_at":"2026-11-18T04:48:54Z","platforms":{"windows":{
            "version":"1.0.2","build":202611180530,"min_os":"10.0",
            "artifacts":{
              "portable":{"url":"https://dl.xiaotu.online/mote/mote-1.0.2-win64-portable.zip",
                          "size":702247,"sha256":"portable-sha"},
              "setup":{"url":"https://dl.xiaotu.online/mote/mote-1.0.2-win64-setup.exe",
                       "size":2655925,"sha256":"setup-sha"}}}}})json",
        UpdatePlatform::Windows, manifest, &error));
    CHECK_EQ(manifest.updated_at, std::string("2026-11-18T04:48:54Z"));
    CHECK_EQ(manifest.build, 202611180530LL);
    CHECK_EQ(manifest.portable.url,
             std::string("https://dl.xiaotu.online/mote/mote-1.0.2-win64-portable.zip"));
    CHECK_EQ(manifest.portable.size, 702247LL);
    CHECK_EQ(manifest.setup.sha256, std::string("setup-sha"));
    CHECK(manifest.dmg.url.empty());
    // 只取自己的平台段：macOS 段的 notes_url 不得泄漏到 Windows 结果
    CHECK(manifest.notes_url.empty());

    // 清单里没有自己的平台段：明确报错
    CHECK(!mote::parseUpdateManifest(
        R"json({"platforms":{"windows":{"version":"1.0.2","build":1,
                 "artifacts":{"setup":{"url":"https://x/setup.exe","size":1}}}}})json",
        UpdatePlatform::Macos, manifest, &error));
    CHECK_EQ(error, std::string("更新清单缺少 macos 平台"));

    // 必填字段与类型校验
    CHECK(!mote::parseUpdateManifest("not json", UpdatePlatform::Macos, manifest, &error));
    CHECK_EQ(error, std::string("更新清单不是合法的 JSON 对象"));
    CHECK(!mote::parseUpdateManifest(R"({"updated_at":"2026-11-18T04:48:54Z"})",
                                     UpdatePlatform::Macos, manifest, &error));
    CHECK_EQ(error, std::string("更新清单缺少 platforms"));
    CHECK(!mote::parseUpdateManifest(R"({"platforms":{"macos":{}}})", UpdatePlatform::Macos,
                                     manifest, &error));
    CHECK_EQ(error, std::string("更新清单缺少 version"));
    CHECK(!mote::parseUpdateManifest(R"({"platforms":{"macos":{"version":"1.0.0"}}})",
                                     UpdatePlatform::Macos, manifest, &error));
    CHECK_EQ(error, std::string("更新清单缺少 artifacts"));
    CHECK(!mote::parseUpdateManifest(
        R"({"platforms":{"macos":{"version":"1.0.0","artifacts":{}}}})",
        UpdatePlatform::Macos, manifest, &error));
    CHECK_EQ(error, std::string("更新清单至少需要 dmg 或 zip 产物"));
    CHECK(!mote::parseUpdateManifest(
        R"({"platforms":{"windows":{"version":"1.0.0","artifacts":{"dmg":{"url":"https://x"}}}}})",
        UpdatePlatform::Windows, manifest, &error));
    CHECK_EQ(error, std::string("更新清单至少需要 setup 或 portable 产物"));
    CHECK(!mote::parseUpdateManifest(
        R"({"platforms":{"macos":{"version":"1","artifacts":{"dmg":{"url":"https://x","size":-1}}}}})",
        UpdatePlatform::Macos, manifest, &error));
    CHECK_EQ(error, std::string("更新清单的 size 不能为负数"));
    CHECK(!mote::parseUpdateManifest(
        R"({"platforms":{"windows":{"version":"1","build":-5,"artifacts":{"setup":{"url":"https://x","size":1}}}}})",
        UpdatePlatform::Windows, manifest, &error));
    CHECK_EQ(error, std::string("更新清单的 build 不能为负数"));

    // 版本比较：数字段比较、缺段补 0、忽略前缀 v 与后缀
    CHECK_EQ(mote::compareVersions("0.3.5", "0.3.5"), 0);
    CHECK_EQ(mote::compareVersions("0.3.10", "0.3.9"), 1);
    CHECK_EQ(mote::compareVersions("1.0", "1.0.0"), 0);
    CHECK_EQ(mote::compareVersions("v0.4", "0.3.9"), 1);
    CHECK_EQ(mote::compareVersions("0.3.5-beta", "0.3.5"), 0);
    CHECK_EQ(mote::compareVersions("0.3", "0.3.1"), -1);

    // 判定：macOS 同版本也参与 build 比较（三仓统一口径）
    UpdateManifest macAvailable;
    CHECK(mote::parseUpdateManifest(
        R"json({"platforms":{"macos":{"version":"1.0.1","min_os":"14.0",
                 "artifacts":{"dmg":{"url":"https://x/a.dmg"}}}}})json",
        UpdatePlatform::Macos, macAvailable, nullptr));
    CHECK(mote::decideUpdate(macAvailable, UpdatePlatform::Macos, "1.0.0", "14.0", 0)
          == UpdateDecision::Available);
    CHECK(mote::decideUpdate(macAvailable, UpdatePlatform::Macos, "1.0.1", "14.0", 0)
          == UpdateDecision::UpToDate);
    CHECK(mote::decideUpdate(macAvailable, UpdatePlatform::Macos, "1.0.2", "14.0", 0)
          == UpdateDecision::UpToDate);
    CHECK(mote::decideUpdate(macAvailable, UpdatePlatform::Macos, "1.0.1", "14.0", 999)
          == UpdateDecision::UpToDate);
    CHECK(mote::decideUpdate(macAvailable, UpdatePlatform::Macos, "1.0.0", "13.6", 0)
          == UpdateDecision::UnsupportedSystem);

    // Fenestra 只接受 app zip；只有 dmg 的旧清单不能触发其自动安装。
    CHECK(mote::decideUpdate(macAvailable, UpdatePlatform::Macos, "1.0.0", "14.0", 0, {}, true)
          == UpdateDecision::Invalid);
    UpdateManifest zipOnly;
    CHECK(mote::parseUpdateManifest(
        R"json({"platforms":{"macos":{"version":"1.0.1",
                 "artifacts":{"zip":{"url":"https://x/a.zip"}}}}})json",
        UpdatePlatform::Macos, zipOnly, nullptr));
    CHECK(mote::decideUpdate(zipOnly, UpdatePlatform::Macos, "1.0.0", "14.0", 0)
          == UpdateDecision::Invalid);
    CHECK(mote::decideUpdate(zipOnly, UpdatePlatform::Macos, "1.0.0", "14.0", 0, {}, true)
          == UpdateDecision::Available);

    // 同版本重发：远端 build 更大才提示（与另两仓共用向量表）
    UpdateManifest macBuild;
    CHECK(mote::parseUpdateManifest(
        R"json({"platforms":{"macos":{"version":"1.0.1","build":2026112002,"min_os":"14.0",
                 "artifacts":{"dmg":{"url":"https://x/a.dmg"}}}}})json",
        UpdatePlatform::Macos, macBuild, nullptr));
    CHECK(mote::decideUpdate(macBuild, UpdatePlatform::Macos, "1.0.1", "14.0", 2026112001)
          == UpdateDecision::Available);
    CHECK(mote::decideUpdate(macBuild, UpdatePlatform::Macos, "1.0.1", "14.0", 2026112002)
          == UpdateDecision::UpToDate);
    CHECK(mote::decideUpdate(macBuild, UpdatePlatform::Macos, "1.0.1", "14.0", 0)
          == UpdateDecision::UpToDate);
#ifdef MOTE_UPDATE_VECTORS
    {
      std::ifstream in(MOTE_UPDATE_VECTORS);
      CHECK(in.good());
      std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      mote::JsonValue vectors;
      CHECK(mote::parseJson(text, vectors));
      const auto &cases = vectors.asObject().at("cases").asArray();
      for (const auto &item : cases) {
        const auto &obj = item.asObject();
        const long long remoteBuild =
            static_cast<long long>(obj.at("remote_build").asNumber());
        const long long localBuild =
            static_cast<long long>(obj.at("local_build").asNumber());
        const std::string body =
            R"json({"platforms":{"macos":{"version":")json" +
            obj.at("remote_version").asString() + R"json(","build":)json" +
            std::to_string(remoteBuild) +
            R"json(,"min_os":"0.0","artifacts":{"dmg":{"url":"https://x/a.dmg"}}}}})json";
        UpdateManifest fromVectors;
        CHECK(mote::parseUpdateManifest(body, UpdatePlatform::Macos, fromVectors, nullptr));
        const bool expected = obj.at("newer").asBool();
        const bool actual =
            mote::decideUpdate(fromVectors, UpdatePlatform::Macos,
                               obj.at("local_version").asString(), "10.0", localBuild) ==
            UpdateDecision::Available;
        CHECK(actual == expected);
      }
    }
#endif
    // 没有 min_os 时不对系统版本设限
    UpdateManifest macAnyOs;
    CHECK(mote::parseUpdateManifest(
        R"json({"platforms":{"macos":{"version":"1.0.1","artifacts":{"dmg":{"url":"https://x/a.dmg"}}}}})json",
        UpdatePlatform::Macos, macAnyOs, nullptr));
    CHECK(macAnyOs.notes_url.empty()); // 可选字段缺席：保持空串，不影响判定
    CHECK(mote::decideUpdate(macAnyOs, UpdatePlatform::Macos, "1.0.0", "10.15", 0)
          == UpdateDecision::Available);

    // 判定：Windows 先比 version，同版本再比 build（build <= 本机 → 无更新）
    UpdateManifest winAvailable;
    CHECK(mote::parseUpdateManifest(
        R"json({"platforms":{"windows":{"version":"1.0.2","build":202611180530,
                 "notes_url":"https://x/notes-1.0.2.html",
                 "artifacts":{"portable":{"url":"https://x/a.zip"}}}}})json",
        UpdatePlatform::Windows, winAvailable, nullptr));
    CHECK_EQ(winAvailable.notes_url, std::string("https://x/notes-1.0.2.html"));
    CHECK(mote::decideUpdate(winAvailable, UpdatePlatform::Windows, "1.0.1", "10.0", 202611180000)
          == UpdateDecision::Available);
    CHECK(mote::decideUpdate(winAvailable, UpdatePlatform::Windows, "1.0.2", "10.0", 202611180529)
          == UpdateDecision::Available);
    CHECK(mote::decideUpdate(winAvailable, UpdatePlatform::Windows, "1.0.2", "10.0", 202611180530)
          == UpdateDecision::UpToDate);
    CHECK(mote::decideUpdate(winAvailable, UpdatePlatform::Windows, "1.0.2", "10.0", 202611190000)
          == UpdateDecision::UpToDate);
    // 本机构建号未知（MOTE_BUILD=0）：跳过 build 比较，仅按 version
    CHECK(mote::decideUpdate(winAvailable, UpdatePlatform::Windows, "1.0.2", "10.0", 0)
          == UpdateDecision::UpToDate);
    CHECK(mote::decideUpdate(winAvailable, UpdatePlatform::Windows, "1.0.1", "10.0", 0)
          == UpdateDecision::Available);

    // 平台产物缺失时判定无效
    CHECK(mote::decideUpdate(UpdateManifest{}, UpdatePlatform::Macos, "1.0.1", "14.0", 0)
          == UpdateDecision::Invalid);
    CHECK(mote::decideUpdate(UpdateManifest{}, UpdatePlatform::Windows, "1.0.1", "10.0", 0)
          == UpdateDecision::Invalid);

    // 灰度分桶：SHA-256(install_id + ":" + build) 取前 4 字节大端 % 100。
    // 向量与 xiaotu / devcard 同输入同结果（唯一口径，见 docs 6.1）。
    CHECK_EQ(mote::rolloutBucket("mote-test-install", 202611180530), 7);
    CHECK_EQ(mote::rolloutBucket("mote-other-install", 202611180530), 36);
    CHECK(mote::rolloutAllows(100, 99));
    CHECK(mote::rolloutAllows(8, 7));
    CHECK(!mote::rolloutAllows(7, 7));
    CHECK(!mote::rolloutAllows(100, -1)); // 无 install_id 的桶不放行
    CHECK(mote::rolloutAllows(150, 99));  // 越界按 100 截断
    CHECK(!mote::rolloutAllows(-1, 0));
    CHECK(!mote::rolloutAllows(0, 0));    // 0%：任何桶都不放行
    CHECK(mote::rolloutAllows(100, 0));   // 100%：所有桶放行
    CHECK(mote::rolloutAllows(100, 99));

    // 灰度清单：解析 rollout_percent / mandatory
    UpdateManifest rolloutManifest;
    CHECK(mote::parseUpdateManifest(
        R"json({"platforms":{"windows":{"version":"1.0.2","build":202611180530,
                 "rollout_percent":8,"artifacts":{"portable":{"url":"https://x/a.zip"}}}}})json",
        UpdatePlatform::Windows, rolloutManifest, nullptr));
    CHECK_EQ(rolloutManifest.rollout_percent, 8);
    CHECK(!rolloutManifest.mandatory);

    // 命中灰度（bucket 7 < 8）→ 可更新；未命中 → RolloutHold
    CHECK(mote::decideUpdate(rolloutManifest, UpdatePlatform::Windows, "1.0.1", "10.0",
                             202611180000, "mote-test-install")
          == UpdateDecision::Available);
    CHECK(mote::decideUpdate(rolloutManifest, UpdatePlatform::Windows, "1.0.1", "10.0",
                             202611180000, "mote-other-install")
          == UpdateDecision::RolloutHold);
    // 分桶只用清单里的远端 build；本机构建号变化不改变命中结果
    CHECK(mote::decideUpdate(rolloutManifest, UpdatePlatform::Windows, "1.0.1", "10.0",
                             202611180001, "mote-test-install")
          == UpdateDecision::Available);
    CHECK(mote::decideUpdate(rolloutManifest, UpdatePlatform::Windows, "1.0.1", "10.0",
                             202611180001, "mote-other-install")
          == UpdateDecision::RolloutHold);
    // 未提供 install_id：跳过灰度，保持旧行为
    CHECK(mote::decideUpdate(rolloutManifest, UpdatePlatform::Windows, "1.0.1", "10.0",
                             202611180000)
          == UpdateDecision::Available);

    // rollout_percent=100 全量放行
    UpdateManifest fullRollout;
    CHECK(mote::parseUpdateManifest(
        R"json({"platforms":{"windows":{"version":"1.0.2","build":202611180530,
                 "rollout_percent":100,"artifacts":{"portable":{"url":"https://x/a.zip"}}}}})json",
        UpdatePlatform::Windows, fullRollout, nullptr));
    CHECK(mote::decideUpdate(fullRollout, UpdatePlatform::Windows, "1.0.1", "10.0", 0,
                             "mote-other-install")
          == UpdateDecision::Available);

    // mandatory 绕过灰度
    CHECK(mote::parseUpdateManifest(
        R"json({"platforms":{"windows":{"version":"1.0.2","build":202611180530,
                 "rollout_percent":1,"mandatory":true,
                 "artifacts":{"portable":{"url":"https://x/a.zip"}}}}})json",
        UpdatePlatform::Windows, fullRollout, nullptr));
    CHECK(fullRollout.mandatory);
    CHECK(mote::decideUpdate(fullRollout, UpdatePlatform::Windows, "1.0.1", "10.0", 0,
                             "mote-other-install")
          == UpdateDecision::Available);

    // 越界 rollout_percent 按边界截断，不让坏字段使整份清单失效
    CHECK(mote::parseUpdateManifest(
        R"json({"platforms":{"windows":{"version":"1.0.2","rollout_percent":150,
                 "artifacts":{"portable":{"url":"https://x/a.zip"}}}}})json",
        UpdatePlatform::Windows, fullRollout, nullptr));
    CHECK_EQ(fullRollout.rollout_percent, 100);
    CHECK(mote::parseUpdateManifest(
        R"json({"platforms":{"windows":{"version":"1.0.2","rollout_percent":-5,
                 "artifacts":{"portable":{"url":"https://x/a.zip"}}}}})json",
        UpdatePlatform::Windows, fullRollout, nullptr));
    CHECK_EQ(fullRollout.rollout_percent, 0);

    // 强制更新：解析 mandatory / 期限 / 原因，并映射固定中文文案
    UpdateManifest mandatoryManifest;
    CHECK(mote::parseUpdateManifest(
        R"json({"platforms":{"windows":{"version":"2.0.0","mandatory":true,
                 "mandatory_reason":"SECURITY","mandatory_deadline":"2026-12-01T00:00:00Z",
                 "artifacts":{"portable":{"url":"https://x/a.zip"}}}}})json",
        UpdatePlatform::Windows, mandatoryManifest, nullptr));
    CHECK(mandatoryManifest.mandatory);
    CHECK_EQ(mandatoryManifest.mandatory_reason, std::string("SECURITY"));
    CHECK_EQ(mandatoryManifest.mandatory_deadline, std::string("2026-12-01T00:00:00Z"));
    CHECK_EQ(mote::mandatoryReasonLabel("SECURITY"), std::string("安全漏洞修复"));
    CHECK_EQ(mote::mandatoryReasonLabel("PROTOCOL"), std::string("协议不兼容"));
    CHECK_EQ(mote::mandatoryReasonLabel("REGULATORY"), std::string("法规或税控要求"));
    CHECK_EQ(mote::mandatoryReasonLabel("MIN_SUPPORTED"), std::string("低于服务端最低支持版本"));
    CHECK(mote::mandatoryReasonLabel("").empty());
    CHECK(mote::mandatoryReasonLabel("UNKNOWN").empty());

    // 期限解析与「到期才强制」：未到期可稍后，到期/无期限立即强制
    std::time_t epoch = -1;
    CHECK(mote::parseIso8601Utc("1970-01-01T00:00:00Z", &epoch));
    CHECK(epoch == 0);
    CHECK(mote::parseIso8601Utc("2026-12-01T00:00:00Z", &epoch));
    CHECK(epoch == 1796083200);
    CHECK(mote::parseIso8601Utc("2024-02-29T12:30:45Z", &epoch)); // 闰日
    CHECK(epoch == 1709209845);
    CHECK(!mote::parseIso8601Utc("2026-12-01", &epoch));
    CHECK(!mote::parseIso8601Utc("2026-12-01T00:00:00+08:00", &epoch));
    CHECK(!mote::parseIso8601Utc("2026-13-01T00:00:00Z", &epoch));
    CHECK(mote::mandatoryActive(mandatoryManifest, 1796083199) == false); // 截止前 1 秒
    CHECK(mote::mandatoryActive(mandatoryManifest, 1796083200) == true);  // 到点即强制
    CHECK(mote::mandatoryActive(mandatoryManifest, 1796083201) == true);

    UpdateManifest noDeadline;
    noDeadline.mandatory = true;
    CHECK(mote::mandatoryActive(noDeadline, 0) == true); // 没期限：立即强制，保持旧行为
    noDeadline.mandatory_deadline = "not-a-date";
    CHECK(mote::mandatoryActive(noDeadline, 0) == true); // 期限非法：按已到期处理
    noDeadline.mandatory = false;
    noDeadline.mandatory_deadline.clear();
    CHECK(mote::mandatoryActive(noDeadline, 2000000000) == false);

    // 强制更新绕过灰度：rollout_percent=1 且未命中桶也下发
    UpdateManifest mandatoryRollout;
    CHECK(mote::parseUpdateManifest(
        R"json({"platforms":{"windows":{"version":"2.0.0","build":202611180530,
                 "rollout_percent":1,"mandatory":true,
                 "artifacts":{"portable":{"url":"https://x/a.zip"}}}}})json",
        UpdatePlatform::Windows, mandatoryRollout, nullptr));
    CHECK(mote::decideUpdate(mandatoryRollout, UpdatePlatform::Windows, "1.0.2", "10.0", 0,
                             "mote-other-install")
          == UpdateDecision::Available);

    // 非强制更新不携带期限/原因：解析时清空，避免 UI 误显示
    UpdateManifest staleMandatory;
    CHECK(mote::parseUpdateManifest(
        R"json({"platforms":{"windows":{"version":"2.0.0","mandatory":false,
                 "mandatory_reason":"SECURITY","mandatory_deadline":"2026-12-01T00:00:00Z",
                 "artifacts":{"portable":{"url":"https://x/a.zip"}}}}})json",
        UpdatePlatform::Windows, staleMandatory, nullptr));
    CHECK(!staleMandatory.mandatory);
    CHECK(staleMandatory.mandatory_reason.empty());
    CHECK(staleMandatory.mandatory_deadline.empty());
}
