#pragma mark - 链接与状态

- (void)showStatus:(NSString *)text
{
    if (text.length == 0)
        return;
    _lastStatus = text;
    if (_controller && _controller->pageReady() && _webview) {
        _windowBridge.subtitle = @"";
        _webview->eval(mote::js::statusMessage(text.UTF8String));
        return;
    }
    _windowBridge.subtitle = text;
}

- (void)openExternalUrl:(const std::string &)rawUrl
{
    NSString *href = [[NSString stringWithUTF8String:rawUrl.c_str()]
        stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (href.length == 0)
        return;
    if ([href hasPrefix:@"#"]) {
        [self showStatus:[NSString stringWithFormat:@"锚点链接 %@ 暂不支持（还没有标题锚点）", href]];
        return;
    }

    NSURL *url = [NSURL URLWithString:href];
    NSString *scheme = url.scheme.lowercaseString;
    if ([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"]
        || [scheme isEqualToString:@"mailto"]) {
        if (![[NSWorkspace sharedWorkspace] openURL:url])
            [self showStatus:[NSString stringWithFormat:@"无法打开链接：%@", href]];
        return;
    }

    NSString *target = [self localPathForLink:href url:url scheme:scheme];
    if (!target)
        return;
    if (target.length == 0 || ![[NSFileManager defaultManager] fileExistsAtPath:target]) {
        MoteAlert(@"链接目标不存在",
                  [NSString stringWithFormat:@"找不到链接指向的文件：\n%@", href]);
        return;
    }
    if (mote::isMarkdownPath(target.UTF8String)) {
        if ([self prepareForReplace:MoteFenestraAfterSaveOpenPath path:target])
            [self openPath:target];
        return;
    }
    [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:target]];
}

// 返回 nil 表示协议不受支持；空字符串由调用方统一报「目标不存在」。
- (NSString *)localPathForLink:(NSString *)href url:(NSURL *)url scheme:(NSString *)scheme
{
    if ([scheme isEqualToString:@"file"])
        return url.path;
    if (scheme.length != 0) {
        [self showStatus:[NSString stringWithFormat:@"不支持打开的链接类型：%@", href]];
        return nil;
    }

    NSString *decoded = href.stringByRemovingPercentEncoding ?: href;
    if ([decoded hasPrefix:@"/"])
        return decoded;
    return [_document.directory stringByAppendingPathComponent:decoded];
}
