#pragma mark - 文档

- (NSString *)displayName
{
    return _document.path.length > 0 ? _document.path.lastPathComponent : @"未命名";
}

- (void)updateWindowTitle
{
    _windowBridge.title = [NSString stringWithFormat:@"%@ - Mote", [self displayName]];
    _windowBridge.documentEdited = _controller && _controller->dirty();
    if (_document.path.length > 0)
        [_windowBridge setRepresentedFilename:_document.path];
    if (KeyLogEnabled())
        std::fprintf(stderr, "NATIVE title=%s dirty=%d\n", _windowBridge.title.UTF8String,
                     _controller && _controller->dirty() ? 1 : 0);
}

- (void)openPath:(NSString *)path
{
    NSError *error = nil;
    NSString *text = [NSString stringWithContentsOfFile:path
                                               encoding:NSUTF8StringEncoding
                                                  error:&error];
    if (!text) {
        MoteAlert(@"无法打开",
                  [NSString stringWithFormat:@"读取文件失败：\n%@\n%@", path,
                                             error.localizedDescription ?: @""]);
        return;
    }
    if ([text hasPrefix:@"\uFEFF"])
        text = [text substringFromIndex:1];
    mote::perfMark("fenestra:file_read_done");

    _document.path = path;
    _document.directory = path.stringByDeletingLastPathComponent;
    _document.lastText = text;
    _controller->setMarkdown(text.UTF8String, _document.directory.UTF8String);
    [self updateWindowTitle];
    if (KeyLogEnabled())
        std::fprintf(stderr, "NATIVE open %s\n", path.UTF8String);
    [self showStatus:[NSString stringWithFormat:@"已打开：%@", path]];
}

- (BOOL)isShowingPath:(NSString *)path
{
    if (_document.path.length == 0 || path.length == 0)
        return NO;
    NSString *a = [_document.path stringByReplacingOccurrencesOfString:@"\\" withString:@"/"]
                      .lowercaseString;
    NSString *b = [path stringByReplacingOccurrencesOfString:@"\\" withString:@"/"]
                      .lowercaseString;
    return [a isEqualToString:b];
}

- (void)openDocument
{
    if (![self prepareForReplace:MoteFenestraAfterSaveOpenDialog path:nil])
        return;
    NSString *dir = _document.directory.length > 0 ? _document.directory : NSHomeDirectory();
    NSString *path = MoteOpenMarkdownPanel(dir);
    if (path.length > 0)
        [self openPath:path];
}

- (void)openPathFromDrop:(const std::string &)path
{
    NSString *target = [NSString stringWithUTF8String:path.c_str()];
    if (target.length == 0)
        return;
    [MoteFenestraAppRouter() openRequestedPath:target];
}

- (void)acceptDroppedName:(const std::string &)name text:(const std::string &)text
{
    (void)name;
    NSString *dropped = [NSString stringWithUTF8String:text.c_str()] ?: @"";
    if (![self prepareForReplace:MoteFenestraAfterSaveDropText path:nil text:dropped])
        return;
    [self loadDroppedText:text];
}

- (void)loadDroppedText:(const std::string &)text
{
    _document.path = nil;
    _document.lastText = [NSString stringWithUTF8String:text.c_str()] ?: @"";
    _controller->setMarkdown(text, "");
    [self updateWindowTitle];
    [self showStatus:@"已载入拖入的文档（未关联磁盘路径，保存时会询问位置）"];
}

- (void)newDocument
{
    if (![self prepareForReplace:MoteFenestraAfterSaveNewDocument path:nil])
        return;
    [self startNewDocument];
}

- (void)startNewDocument
{
    _document.path = nil;
    _document.lastText = @"";
    _document.saveAsRequested = NO;
    _controller->newDocument();
    [self updateWindowTitle];
    [self showStatus:@"已新建空白文档（未命名，保存时会询问位置）"];
}

- (void)beginSaveAs:(BOOL)saveAs
{
    _document.saveAsRequested = saveAs;
    _controller->requestSnapshot();
}

- (void)saveText:(const std::string &)text
{
    const BOOL wantsSaveAs = _document.saveAsRequested;
    _document.saveAsRequested = NO;

    NSString *content = [NSString stringWithUTF8String:text.c_str()] ?: @"";
    NSString *path = _document.path;
    if (path.length == 0 || wantsSaveAs) {
        path = [self pathForSaveAsFrom:path];
        if (path.length == 0) {
            [self resetAfterSave];
            return;
        }
    }

    NSData *data = [content dataUsingEncoding:NSUTF8StringEncoding];
    NSError *error = nil;
    if (![data writeToFile:path options:NSDataWritingAtomic error:&error]) {
        MoteAlert(@"保存失败",
                  [NSString stringWithFormat:@"无法写入文件：\n%@\n%@", path,
                                             error.localizedDescription ?: @""]);
        [self resetAfterSave];
        return;
    }

    _document.path = path;
    _document.directory = path.stringByDeletingLastPathComponent;
    _document.lastText = content;
    _controller->notifySaved(text);
    _controller->setBaseDir(_document.directory.UTF8String);
    [self updateWindowTitle];
    if (KeyLogEnabled())
        std::fprintf(stderr, "NATIVE save %s bytes=%lu\n", path.UTF8String,
                     (unsigned long)[content lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
    [self showStatus:[NSString stringWithFormat:@"已保存：%@", path]];
    [self runAfterSave];
}

- (NSString *)pathForSaveAsFrom:(NSString *)path
{
    NSString *dir = _document.directory.length > 0 ? _document.directory : NSHomeDirectory();
    NSString *suggested = path.length > 0
        ? path
        : [dir stringByAppendingPathComponent:@"未命名.md"];
    const char *forced = std::getenv("MOTE_SAVE_AS");
    if (forced && *forced) {
        path = [NSString stringWithUTF8String:forced];
    } else {
        path = MoteSavePanel(@"另存为", suggested, @"md");
    }
    if (path.length > 0 && path.pathExtension.length == 0)
        path = [path stringByAppendingPathExtension:@"md"];
    return path;
}

- (BOOL)prepareForReplace:(MoteFenestraAfterSave)after path:(NSString *)path
{
    return [self prepareForReplace:after path:path text:nil];
}

- (BOOL)prepareForReplace:(MoteFenestraAfterSave)after
                     path:(NSString *)path
                     text:(NSString *)text
{
    if (!_controller->dirty())
        return YES;

    const MoteSaveChoice choice = MoteConfirmUnsaved([self displayName]);
    if (choice == MoteSaveChoiceCancel)
        return NO;
    if (choice == MoteSaveChoiceDiscard)
        return YES;

    _after.action = after;
    _after.path = path;
    _after.text = text;
    _controller->requestSnapshot();
    return NO;
}

- (void)runAfterSave
{
    const MoteFenestraAfterSave after =
        static_cast<MoteFenestraAfterSave>(_after.action);
    NSString *path = _after.path;
    NSString *text = _after.text;
    [self resetAfterSave];

    switch (after) {
    case MoteFenestraAfterSaveOpenDialog:
        [self openDocument];
        break;
    case MoteFenestraAfterSaveOpenPath:
        if (path.length > 0)
            [self openPath:path];
        break;
    case MoteFenestraAfterSaveNewDocument:
        [self startNewDocument];
        break;
    case MoteFenestraAfterSaveClose:
        [_windowBridge performClose:nil];
        break;
    case MoteFenestraAfterSaveExportPdf:
        [self exportPdf];
        break;
    case MoteFenestraAfterSaveDropText:
        [self loadDroppedText:text.UTF8String ? std::string(text.UTF8String) : std::string()];
        break;
    case MoteFenestraAfterSaveNone:
        break;
    }
}

- (void)resetAfterSave
{
    [_after reset];
}
