#import "updater.h"

// macOS 更新适配器：只实现「网络 / 持久化 / 原生弹窗 / 安装入口」四件事，
// 状态机（时机、节流、验签→解析→判定、跳过规则、文案）全部在 mote::UpdateEngine，
// 与 Windows 共用同一份，见 modules/update/include/mote/update_engine.h。
// 旧 Mote 壳由 Sparkle 安装；MoteFenestra 不链接 Sparkle，使用 v2 zip 与
// Fenestra ApplyStrategy 交换 .app 后重启。
//
// 实现按职责拆到同目录 updater_*.inc；这些文件只由本编译单元内联，
// 因此 Mote / MoteFenestra 的 CMake 源文件列表无需变化。

#include "mote/update_engine.h"

#if defined(MOTE_FENESTRA_UPDATER)
#include "fns/updater/apply.h"
#include "fns/updater/http.h"
#include "fns/updater/keyring.h"
#include "fns/updater/updater.h"
#include "mote/update_fenestra.h"
#ifndef MOTE_UPDATE_MANIFEST_URL
#define MOTE_UPDATE_MANIFEST_URL \
    "https://dl.xiaotu.online/mote/updates/stable/manifest.json"
#endif
#endif

#include <dispatch/dispatch.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

const NSTimeInterval kRequestTimeout = 30.0;

#include "updater_mac_http.inc"

#if defined(MOTE_FENESTRA_UPDATER)
// Fenestra 壳明确不使用 Sparkle，即使机器上存在其头文件也不引入。
#define MOTE_HAS_SPARKLE 0
#elif __has_include(<Sparkle/Sparkle.h>)
#import <Sparkle/Sparkle.h>
#define MOTE_HAS_SPARKLE 1
#else
#define MOTE_HAS_SPARKLE 0
#endif

namespace {

const NSTimeInterval kStartupDelay = 10.0;
const NSTimeInterval kCheckInterval = 24 * 60 * 60;

// 沿用旧版 NSUserDefaults 键名，升级后不丢「稍后」记录与灰度分桶标识
NSString *const kLastCheckAtKey = @"MoteLastUpdateCheckAt";
NSString *const kSkippedVersionKey = @"MoteSkippedUpdateVersion";
NSString *const kInstallIdKey = @"MoteInstallId";

bool LogEnabled() { return std::getenv("MOTE_KEYLOG") != nullptr; }

void EngineLog(const std::string &line)
{
    if (LogEnabled())
        std::fprintf(stderr, "%s\n", line.c_str());
}

void ShellLog(const char *format, ...) __attribute__((format(printf, 1, 2)));
void ShellLog(const char *format, ...)
{
    if (!LogEnabled())
        return;
    va_list args;
    va_start(args, format);
    std::fprintf(stderr, "NATIVE update ");
    std::vfprintf(stderr, format, args);
    std::fprintf(stderr, "\n");
    va_end(args);
}

NSString *ToStr(const std::string &text)
{
    return [NSString stringWithUTF8String:text.c_str()] ?: @"";
}
std::string FromStr(NSString *text) { return text ? std::string(text.UTF8String) : std::string(); }

#include "updater_fenestra_install.inc"
#include "updater_adapters.inc"

} // namespace

#include "updater_controller.inc"
