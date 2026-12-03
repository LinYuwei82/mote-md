#pragma once

#import <Cocoa/Cocoa.h>

// 把 resources/web 的 editor.html/css/js、代码字体与 mermaid 拼成单页，
// 并写入稳定的缓存目录。directory 为空表示未命名文档（不插 <base>）。
// 页面本身仍是 resources/web/editor.html，前端构建方式不变。
NSString *MoteFenestraWritePage(NSString *directory);

// 开发态：MOTE_DEV_URL 非空时返回指向 Vite dev server 的页面 URL（带 #g<generation>）。
// 返回 nil 表示未启用开发态，调用方应继续走 MoteFenestraWritePage。
NSString *MoteFenestraDevPageUrl(NSString *directory, unsigned long long generation, BOOL blank);
