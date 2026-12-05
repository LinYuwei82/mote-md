// 平台引擎适配器：清单拉取、设置持久化、原生提示与安装入口。
// 由 updater.mm 在匿名 namespace 中内联。
class MacFetcher : public mote::ManifestFetcher {
public:
    void asyncGet(const std::string &url, Callback done) override
    {
#if defined(MOTE_FENESTRA_UPDATER)
        // MacHttpClient 的同步接口放到后台队列取回，再切回主线程交给引擎
        // （引擎要求 onManifest 在主线程）。
        std::shared_ptr<fns::updater::HttpClient> client =
            std::make_shared<MacHttpClient>();
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
          int status = 0;
          std::string body;
          std::string error;
          if (auto response = client->get(url)) {
              status = response->status;
              body = std::move(response->body);
          } else {
              error = UpdateErrorText(response.error());
          }
          dispatch_async(dispatch_get_main_queue(), ^{
            if (done)
                done(status, std::move(body), std::move(error));
          });
        });
#else
        NSURL *nsUrl = [NSURL URLWithString:ToStr(url)];
        if (!nsUrl) {
            if (done)
                done(0, "", "更新地址不合法");
            return;
        }
        NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:nsUrl];
        request.timeoutInterval = kRequestTimeout;
        request.cachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
        NSURLSessionDataTask *task = [NSURLSession.sharedSession
            dataTaskWithRequest:request
              completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
                const NSInteger status = [response isKindOfClass:NSHTTPURLResponse.class]
                    ? ((NSHTTPURLResponse *)response).statusCode
                    : 0;
                const std::string body(data ? (const char *)data.bytes : "",
                                       data ? data.length : 0);
                const std::string reason =
                    error ? FromStr(error.localizedDescription) : std::string();
                // 引擎要求结果回到主线程
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (done)
                        done((int)status, body, reason);
                });
              }];
        [task resume];
#endif
    }
};

class MacStore : public mote::SettingsStore {
public:
    std::string getString(const std::string &key) override
    {
        return FromStr([NSUserDefaults.standardUserDefaults stringForKey:DefaultKey(key)]);
    }
    void setString(const std::string &key, const std::string &value) override
    {
        [NSUserDefaults.standardUserDefaults setObject:ToStr(value) forKey:DefaultKey(key)];
    }
    void clearString(const std::string &key) override
    {
        [NSUserDefaults.standardUserDefaults removeObjectForKey:DefaultKey(key)];
    }
    std::string newInstallId() override { return FromStr(NSUUID.UUID.UUIDString); }

private:
    static NSString *DefaultKey(const std::string &key)
    {
        if (key == mote::update_keys::kLastCheckAt)
            return kLastCheckAtKey;
        if (key == mote::update_keys::kSkippedVersion)
            return kSkippedVersionKey;
        return ToStr("Mote" + key);
    }
};

class MacUi : public mote::UpdateUi {
public:
    void showAlert(const std::string &title, const std::string &body) override
    {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = ToStr(title);
        alert.informativeText = ToStr(body);
        alert.alertStyle = NSAlertStyleInformational;
        [alert addButtonWithTitle:@"好"];
        [NSApp activateIgnoringOtherApps:YES];
        [alert runModal];
    }

    Choice showPrompt(const mote::PromptSpec &spec) override
    {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = ToStr(spec.title);
        alert.informativeText = ToStr(spec.body);
        alert.alertStyle = spec.force ? NSAlertStyleCritical : NSAlertStyleInformational;
        [alert addButtonWithTitle:spec.force ? @"立即更新" : @"下载并安装"];
        if (spec.allow_later)
            [alert addButtonWithTitle:@"稍后"];

        if (!spec.notes_url.empty())
            AttachNotesLink(alert, spec.notes_url);

        [NSApp activateIgnoringOtherApps:YES];
        return [alert runModal] == NSAlertFirstButtonReturn ? Choice::Install : Choice::Later;
    }

private:
    static void AttachNotesLink(NSAlert *alert, const std::string &notesUrlText)
    {
        NSURL *notesUrl = [NSURL URLWithString:ToStr(notesUrlText)];
        if (!notesUrl)
            return;
        NSString *linkText = @"查看完整更新说明…";
        NSMutableAttributedString *attr =
            [[NSMutableAttributedString alloc] initWithString:linkText];
        [attr addAttribute:NSLinkAttributeName value:notesUrl
                    range:NSMakeRange(0, linkText.length)];
        [attr addAttribute:NSFontAttributeName
                    value:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]
                    range:NSMakeRange(0, linkText.length)];
        NSTextField *link = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 240, 16)];
        [link setEditable:NO];
        [link setSelectable:YES];
        link.allowsEditingTextAttributes = YES;
        link.drawsBackground = NO;
        link.bordered = NO;
        link.attributedStringValue = attr;
        alert.accessoryView = link;
    }
};

class MacInstaller : public mote::PlatformInstaller {
public:
#if !defined(MOTE_FENESTRA_UPDATER)
    std::function<void()> triggerSparkle; // 仅旧 Mote 壳：由 MoteUpdater 注入
#endif

    bool preflight(std::string *title, std::string *body) override
    {
        // Sparkle 与 Fenestra bundle 交换都不能可靠处理 translocation。
        if ([NSBundle.mainBundle.bundlePath containsString:@"/AppTranslocation/"]) {
            *title = "需要先移动到“应用程序”";
            *body = "Mote 正在从系统临时位置运行，无法自动安装。\n\n"
                    "请退出 Mote，把它拖到“应用程序”文件夹，重新打开后再检查更新。";
            return false;
        }
        return true;
    }

    long long preferredArtifactSize(const mote::UpdateManifest &manifest) override
    {
#if defined(MOTE_FENESTRA_UPDATER)
        return manifest.macos_zip.size;
#else
        return manifest.dmg.size;
#endif
    }

    void install(const mote::UpdateManifest &manifest,
                 const std::string &manifestText) override
    {
#if defined(MOTE_FENESTRA_UPDATER)
        InstallFenestraZip(manifest, manifestText);
#elif MOTE_HAS_SPARKLE
        ShellLog("install via Sparkle version=%s", manifest.version.c_str());
        if (triggerSparkle)
            triggerSparkle();
#else
        ShellLog("Sparkle 未链接，退回浏览器下载 version=%s", manifest.version.c_str());
        NSString *url = ToStr(manifest.dmg.url);
        if (url.length > 0)
            [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:url]];
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = @"未安装 Sparkle";
        alert.informativeText = @"当前构建缺少 Sparkle.framework，已为你打开更新包下载地址，请手动安装。";
        [alert addButtonWithTitle:@"好"];
        [alert runModal];
#endif
    }
};

// 清单地址：MOTE_UPDATE_URL 覆盖（本地联调）。
// Fenestra 使用编译期 manifest URL；旧 Mote 壳继续从 SUFeedURL 推导同目录清单。
std::string ResolveManifestUrl()
{
    const char *overrideUrl = std::getenv("MOTE_UPDATE_URL");
    if (overrideUrl && *overrideUrl)
        return overrideUrl;
#if defined(MOTE_FENESTRA_UPDATER)
    return MOTE_UPDATE_MANIFEST_URL;
#else
    NSString *feed = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"SUFeedURL"];
    if (feed.length == 0)
        return std::string();
    NSURL *feedUrl = [NSURL URLWithString:feed];
    if (!feedUrl)
        return std::string();
    return FromStr([[feedUrl URLByDeletingLastPathComponent]
        URLByAppendingPathComponent:@"manifest.json"].absoluteString);
#endif
}
