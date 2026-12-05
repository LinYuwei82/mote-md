#!/usr/bin/env node
/*
 * 编辑器事件回归：同一组用例可在 node / jsc 下运行。
 * 各 event_test_*.js 共享一个全局词法环境，由本入口按依赖顺序加载。
 *
 * 用法：
 *   node tools/editor/test_events.js [--from-src] [--verbose]
 *   jsc tools/editor/test_events.js [-- --from-src]
 */
(function runEventTestSuite() {
  var IS_JSC = typeof readFile === 'function' && typeof print === 'function';
  // Node 可从 import.meta/filename 定位；JSC 的 load 使用当前工作目录，
  // 因此仍要求按 run_tests.sh 的方式从仓库根调用。
  var base = 'tools/editor/';
  if (!IS_JSC) {
    var pathModule = require('path');
    base = pathModule.join(pathModule.dirname(__filename));
    if (!base.endsWith(pathModule.sep))
      base += pathModule.sep;
    process.chdir(pathModule.resolve(base, '../..'));
  }
  var files = [
    'event_test_bootstrap.js',
    'event_test_events.js',
    'event_test_element.js',
    'event_test_document.js',
    'event_test_harness.js',
    'event_test_case_shortcuts.js',
    'event_test_case_editing.js',
    'event_test_case_history.js',
    'event_test_case_toc.js',
    'event_test_cases.js'
  ];
  for (var i = 0; i < files.length; i++) {
    var path = base + files[i];
    if (IS_JSC) {
      load(path);
    } else {
      // vm 脚本运行在全局上下文；临时暴露 CommonJS 的 require 给引导分片。
      globalThis.require = require;
      require('vm').runInThisContext(require('fs').readFileSync(path, 'utf8'), {
        filename: path
      });
    }
  }
  main();
})();
