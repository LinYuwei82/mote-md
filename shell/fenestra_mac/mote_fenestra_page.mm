#import "mote_fenestra_page.h"

#include <cstdlib>
#include <unistd.h>

namespace {

NSString *ReadBundleText(NSString *name, NSString *ext, NSString *subdir)
{
    NSURL *url = [[NSBundle mainBundle] URLForResource:name
                                         withExtension:ext
                                          subdirectory:subdir];
    if (!url)
        return nil;
    return [NSString stringWithContentsOfURL:url encoding:NSUTF8StringEncoding error:NULL];
}

// MOTE_INLINE_PROTO=0/false/off/no 时关闭行内标记（与旧壳一致）
BOOL InlineProtoEnabled(void)
{
    const char *raw = std::getenv("MOTE_INLINE_PROTO");
    if (!raw)
        return YES;
    NSString *value = [[[NSString stringWithUTF8String:raw]
        stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]]
        lowercaseString];
    return !([value isEqualToString:@"0"] || [value isEqualToString:@"false"]
             || [value isEqualToString:@"off"] || [value isEqualToString:@"no"]);
}

NSString *HtmlEscaped(NSString *text)
{
    NSMutableString *out = [text mutableCopy];
    [out replaceOccurrencesOfString:@"&" withString:@"&amp;" options:0
                              range:NSMakeRange(0, out.length)];
    [out replaceOccurrencesOfString:@"\"" withString:@"&quot;" options:0
                              range:NSMakeRange(0, out.length)];
    [out replaceOccurrencesOfString:@"<" withString:@"&lt;" options:0
                              range:NSMakeRange(0, out.length)];
    [out replaceOccurrencesOfString:@">" withString:@"&gt;" options:0
                              range:NSMakeRange(0, out.length)];
    return out;
}

// 路径转 URL：保留 / 分段，反斜杠统一成 /，其余按 UTF-8 百分号转义。
// dev server 会把整段 pathname 解码后再落盘，所以 / 不能被编码。
NSString *PercentEncodePath(NSString *directory)
{
    NSString *normalized = [directory stringByReplacingOccurrencesOfString:@"\\"
                                                                 withString:@"/"];
    NSCharacterSet *allowed = [NSCharacterSet characterSetWithCharactersInString:
        @"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~/"];
    return [normalized stringByAddingPercentEncodingWithAllowedCharacters:allowed] ?: @"";
}

// 代码字体随包分发：以 base64 @font-face 内联，避免页面（文档目录为 baseURL）
// 用相对路径找不到 bundle 里的字体。
NSString *FontFaceCSS(void)
{
    static NSString *css;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSURL *url = [[NSBundle mainBundle] URLForResource:@"JetBrainsMono-Light"
                                             withExtension:@"ttf"
                                              subdirectory:@"fonts"];
        NSData *data = url ? [NSData dataWithContentsOfURL:url] : nil;
        if (data.length == 0) {
            css = @"";
            return;
        }
        css = [NSString stringWithFormat:
            @"@font-face{font-family:'JetBrains Mono';"
             "src:url(data:font/ttf;base64,%@) format('truetype');"
             "font-weight:300;font-style:normal;font-display:block;}",
            [data base64EncodedStringWithOptions:0]];
    });
    return css;
}

NSString *PageTemplate(void)
{
    static NSString *page;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSString *html = ReadBundleText(@"editor", @"html", @"web");
        NSString *css = ReadBundleText(@"editor", @"css", @"web");
        NSString *js = ReadBundleText(@"editor", @"js", @"web");
        if (html.length == 0 || css.length == 0 || js.length == 0) {
            page = @"<html><body>缺少前端资源</body></html>";
            return;
        }
        NSString *mermaidStub = @"";
        if ([[NSBundle mainBundle] URLForResource:@"mermaid.min"
                                    withExtension:@"js"
                                     subdirectory:@"web"]) {
            mermaidStub = [NSString stringWithFormat:
                @"window.MOTE_MERMAID_SRC=\".mote-mermaid-%d.js\";", (int)getpid()];
        }
        NSMutableString *built = [html mutableCopy];
        NSString *style = [FontFaceCSS() stringByAppendingString:css];
        [built replaceOccurrencesOfString:@"__MOTE_CSS__"
                               withString:style
                                  options:0
                                    range:NSMakeRange(0, built.length)];
        [built replaceOccurrencesOfString:@"__MOTE_MERMAID__"
                               withString:mermaidStub
                                  options:0
                                    range:NSMakeRange(0, built.length)];
        NSString *flag = InlineProtoEnabled()
            ? @"window.MOTE_INLINE_PROTO=true;"
            : @"window.MOTE_INLINE_PROTO=false;";
        if (std::getenv("MOTE_PERF"))
            flag = [flag stringByAppendingString:@"window.MOTE_PERF=true;"];
        [built replaceOccurrencesOfString:@"__MOTE_JS__"
                               withString:[flag stringByAppendingString:js]
                                  options:0
                                    range:NSMakeRange(0, built.length)];
        page = [built copy];
    });
    return page;
}

NSString *PageDirectory(void)
{
    NSString *dir = [NSHomeDirectory()
        stringByAppendingPathComponent:@"Library/Caches/MoteFenestra"];
    [[NSFileManager defaultManager] createDirectoryAtPath:dir
                              withIntermediateDirectories:YES
                                               attributes:nil
                                                    error:NULL];
    return dir;
}

void CopyMermaidIfNeeded(NSString *pageDir)
{
    NSFileManager *fm = [NSFileManager defaultManager];
    NSURL *source = [[NSBundle mainBundle] URLForResource:@"mermaid.min"
                                            withExtension:@"js"
                                             subdirectory:@"web"];
    if (!source)
        return;
    NSString *target = [pageDir stringByAppendingPathComponent:
        [NSString stringWithFormat:@".mote-mermaid-%d.js", (int)getpid()]];
    unsigned long long want = [[fm attributesOfItemAtPath:source.path error:NULL] fileSize];
    unsigned long long have = [[fm attributesOfItemAtPath:target error:NULL] fileSize];
    if (want > 0 && have != want) {
        [fm removeItemAtPath:target error:NULL];
        [fm copyItemAtPath:source.path toPath:target error:NULL];
    }
}

} // namespace

NSString *MoteFenestraDevPageUrl(NSString *directory, unsigned long long generation, BOOL blank)
{
    const char *raw = std::getenv("MOTE_DEV_URL");
    if (!raw || !*raw)
        return nil;
    NSMutableString *url = [NSMutableString stringWithUTF8String:raw];
    if ([url rangeOfString:@"editor.html"].location == NSNotFound) {
        if (![url hasSuffix:@"/"])
            [url appendString:@"/"];
        [url appendString:@"editor.html"];
    }
    [url appendString:([url rangeOfString:@"?"].location == NSNotFound ? @"?" : @"&")];
    [url appendString:@"shell=mac"];
    if (directory.length > 0)
        [url appendFormat:@"&base=%@", PercentEncodePath(directory)];
    if (blank)
        [url appendString:@"&blank=1"];
    [url appendFormat:@"#g%llu", generation];
    return url;
}

NSString *MoteFenestraWritePage(NSString *directory)
{
    NSString *pageDir = PageDirectory();
    CopyMermaidIfNeeded(pageDir);

    NSMutableString *page = [PageTemplate() mutableCopy];
    if (directory.length > 0) {
        NSString *base = [[NSURL fileURLWithPath:directory isDirectory:YES] absoluteString];
        if (![base hasSuffix:@"/"])
            base = [base stringByAppendingString:@"/"];
        // 只替换页面模板自己的第一处 </head>，避免改到内嵌 JS 里的字面量。
        NSRange head = [page rangeOfString:@"</head>"];
        if (head.location != NSNotFound) {
            NSString *tag = [NSString stringWithFormat:@"<base href=\"%@\"></head>",
                                                      HtmlEscaped(base)];
            [page replaceCharactersInRange:head withString:tag];
        }
    }

    NSString *path = [pageDir stringByAppendingPathComponent:
        [NSString stringWithFormat:@".mote-preview-%d.html", (int)getpid()]];
    if (![page writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:NULL]) {
        NSLog(@"MoteFenestra: 无法写入临时页面 %@", path);
        return nil;
    }
    return path;
}
