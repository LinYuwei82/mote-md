// core 无窗口单测入口：共享断言/TestHost 在 core_test_support.h，
// 各领域用例放在 core_test_*.inc；本文件只负责按原顺序注册。

#include "core_test_support.h"

#include "core/json.h"
#include "core/base64.h"
#include "core/block_layout.h"
#include "core/command_table.h"
#include "core/image_store.h"
#include "core/inject_chunks.h"
#include "core/js_bridge.h"
#include "core/json.h"
#include "core/paths.h"
#include "core/recent_files.h"
#include "core/text_encoding.h"
#include "mote/update.h"
#include "mote/verify_signature.h"

using mote::JsonValue;

#include <cstring>
#include <set>
#include <iterator>

#include "core_test_json_update.inc"
#include "core_test_crypto.inc"
#include "core_test_editor.inc"
#include "core_test_layout_commands.inc"
#include "core_test_update_engine.inc"
#include "core_test_update_fallback.inc"
#include "core_test_recent_files.inc"

int main()
{
    testJson();
    testUpdate();
    testUpdateEngine();
    testUpdateEnvelopeFallback();
    testVerifySignature();
    testSignedEnvelope();
    testBase64();
    testPaths();
    testTextEncoding();
    testImageStore();
    testPendingMarkdown();
    testChangeBaseDirReloads();
    testMessageDispatch();
    testDirtyTracking();
    testClipboardCommands();
    testInjectDocumentHook();
    testClipboardImagePaste();
    testChunkSplitting();
    testBlockLayout();
    testImageMessages();
    testPdfPending();
    testCommandTable();
    testRecentFiles();

    if (gFailures == 0) {
        std::printf("core 单测通过：%d 项断言\n", gChecks);
        return 0;
    }
    std::fprintf(stderr, "core 单测失败：%d/%d\n", gFailures, gChecks);
    return 1;
}
