#!/usr/bin/env node
/*
 * Mote 前端事件级测试骨架（P1 行为保障）。
 *
 * 目标：在分片命名空间化后保持页面 ↔ 宿主的消息协议不变，用真实事件驱动
 * 最小 DOM 垫片做协议级回归。后续 P3 子系统抽离继续以这里为底线。
 *
 * 明确是骨架，不是完整浏览器：
 *   - DOM 垫片只实现编辑器实际用到的子集（元素树/事件冒泡/classList/dataset/
 *     querySelector 的简单选择器等），不解析 innerHTML；
 *   - setTimeout 换成可控队列，时延由 flushTimers 显式推进，结果可重复；
 *   - 不加载 mermaid / 真实字体 / 真实选区，命中这些路径的用例需先补垫片。
 *
 * 扩展方式：在文件末尾的 TEST 列表里追加用例，用 fire(target, type, props)
 * 造事件、takeMessages() 取消息，断言 window.webkit.messageHandlers.mote 的
 * 收包内容。
 *
 * 运行（在仓库根）：
 *   node tools/editor/test_events.js
 *   /System/Library/Frameworks/JavaScriptCore.framework/Versions/A/Helpers/jsc \
 *     tools/editor/test_events.js
 *
 * 有 src 清单时默认拼接源码分片，否则回退到构建产物 editor.js；node 下可用
 * --from-src 强制走源码，--verbose 打印每条消息（jsc 不接受脚本参数）。
 */
'use strict';

var IS_JSC = typeof readFile === 'function' && typeof print === 'function';
var fs = IS_JSC ? null : require('fs');
var argv = (!IS_JSC && typeof process !== 'undefined' && process.argv)
  ? process.argv.slice(2) : [];
var FORCE_FROM_SRC = argv.indexOf('--from-src') >= 0;
var VERBOSE = argv.indexOf('--verbose') >= 0;

var BUNDLE = 'resources/web/editor.js';
var SRC_MANIFEST = 'resources/web/src/editor.manifest.json';

function readText(path) {
  if (IS_JSC)
    return readFile(path);
  return fs.readFileSync(path, 'utf8');
}

function exists(path) {
  if (IS_JSC) {
    try {
      readFile(path);
      return true;
    } catch (error) {
      return false;
    }
  }
  return fs.existsSync(path);
}

function out(line) {
  if (IS_JSC)
    print(line);
  else
    console.log(line);
}

function failLine(line) {
  if (IS_JSC)
    print(line);
  else
    console.error(line);
}

function finish(code) {
  if (IS_JSC)
    quit(code);
  else
    process.exitCode = code;
}

/* ------------------------- 可控时钟 ------------------------- */
