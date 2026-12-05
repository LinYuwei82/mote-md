#pragma mark - 导出

- (void)exportPdf
{
    if (_document.path.length == 0) {
        _document.saveAsRequested = YES;
        _after.action = MoteFenestraAfterSaveExportPdf;
        _controller->requestSnapshot();
        return;
    }
    NSString *suggested = [_document.path.stringByDeletingPathExtension
        stringByAppendingPathExtension:@"pdf"];
    const char *forced = std::getenv("MOTE_PDF_AS");
    NSString *path = forced && *forced
        ? [NSString stringWithUTF8String:forced]
        : MoteSavePanel(@"导出 PDF", suggested, @"pdf");
    if (path.length == 0)
        return;
    if (path.pathExtension.length == 0)
        path = [path stringByAppendingPathExtension:@"pdf"];
    [self showStatus:@"正在导出 PDF…"];
    _controller->requestExportPdf(path.UTF8String);
}

- (void)requestPdfExport:(const std::string &)path
{
    NSString *target = [NSString stringWithUTF8String:path.c_str()] ?: @"";
    if (!_webViewBridge) {
        [self showStatus:@"导出失败：页面还没准备好"];
        return;
    }
    // 与旧壳共用 pdf_export.mm：先进入导出态并取安全切点，再按 A4 分页抓取、
    // 拼装；不能走框架 export_pdf 的整页 createPDF，否则会丢页边距与分页。
    __weak MoteFenestraShell *weakSelf = self;
    MoteExportPdf(_webViewBridge, path,
                  [weakSelf, target](bool ok, const std::string &message) {
                    MoteFenestraShell *shell = weakSelf;
                    if (!shell)
                        return;
                    if (ok) {
                        [shell showStatus:[NSString stringWithFormat:@"已导出到 %@", target]];
                        return;
                    }
                    NSString *reason = message.empty()
                        ? @"导出失败"
                        : [NSString stringWithUTF8String:message.c_str()];
                    [shell showStatus:reason];
                    MoteAlert(@"导出失败", reason);
                  });
}

- (void)htmlExportReady:(const std::string &)html
{
    NSString *content = [NSString stringWithUTF8String:html.c_str()] ?: @"";
    NSString *path = [self htmlExportPath];
    if (path.length == 0)
        return;

    int missing = 0;
    NSString *inlined = MoteInlineLocalImages(content, _document.directory, &missing);
    NSData *data = [inlined dataUsingEncoding:NSUTF8StringEncoding];
    NSError *error = nil;
    if (![data writeToFile:path options:NSDataWritingAtomic error:&error]) {
        MoteAlert(@"导出失败",
                  [NSString stringWithFormat:@"无法写入文件：\n%@\n%@", path,
                                             error.localizedDescription ?: @""]);
        return;
    }
    [self reportHtmlExport:path bytes:data.length missing:missing];
}

- (NSString *)htmlExportPath
{
    NSString *suggested = nil;
    if (_document.path.length > 0) {
        suggested = [_document.path.stringByDeletingPathExtension
            stringByAppendingPathExtension:@"html"];
    } else {
        NSString *dir = _document.directory.length > 0 ? _document.directory : NSHomeDirectory();
        suggested = [dir stringByAppendingPathComponent:@"未命名.html"];
    }
    const char *forced = std::getenv("MOTE_EXPORT_AS");
    NSString *path = forced && *forced
        ? [NSString stringWithUTF8String:forced]
        : MoteSavePanel(@"导出 HTML", suggested, @"html");
    if (path.length > 0 && path.pathExtension.length == 0)
        path = [path stringByAppendingPathExtension:@"html"];
    return path;
}

- (void)reportHtmlExport:(NSString *)path bytes:(NSUInteger)bytes missing:(int)missing
{
    const double kb = static_cast<double>(bytes) / 1024.0;
    if (missing > 0) {
        [self showStatus:[NSString stringWithFormat:@"已导出 %@（%.0f KB），%d 张图片读取失败",
                                                   path, kb, missing]];
    } else {
        [self showStatus:[NSString stringWithFormat:@"已导出 %@（%.0f KB）", path, kb]];
    }
}
