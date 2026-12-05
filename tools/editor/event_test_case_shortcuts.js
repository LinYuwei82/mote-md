function registerShortcutTests(ctx) {
  var doc = ctx.doc;
  var editor = ctx.editor;
  var mote = ctx.mote;

  // 1. 页面启动握手：IIFE 末尾必须恰好发一次 ready。
  runTest('boot/ready：加载后握手恰好一次', function () {
    var ready = messagesOfType(MESSAGES, 'ready');
    assertEqual(ready.length, 1, 'ready 数量');
    assertEqual(MESSAGES[0].type, 'ready', '首条消息类型');
    assertEqual(typeof mote.state, 'function', 'mote.state 类型');
    takeMessages();
  });

  // 2. 宿主快捷键：Cmd/Ctrl+S 由页面算整篇文本后回传 save。
  runTest('keydown/meta+S：回传 save 文本', function () {
    takeMessages();
    var event = fire(doc, 'keydown', { key: 's', metaKey: true });
    var list = takeMessages();
    assertEqual(messagesOfType(list, 'save').length, 1, 'save 数量');
    assertEqual(list[0].type, 'save', '消息类型');
    assertEqual(list[0].text, '', 'save.text');
    assert(event.defaultPrevented, '快捷键应 preventDefault');
  });

  // 3. Cmd/Ctrl+O 交给外壳弹打开面板。
  runTest('keydown/meta+O：请求宿主打开文件', function () {
    takeMessages();
    var event = fire(doc, 'keydown', { key: 'o', ctrlKey: true });
    var list = takeMessages();
    assertEqual(messagesOfType(list, 'open').length, 1, 'open 数量');
    assertEqual(list[0].type, 'open', '消息类型');
    assert(event.defaultPrevented, '快捷键应 preventDefault');
  });

  // 4. 无修饰键的普通按键不应触发宿主消息。
  runTest('keydown/plain：普通按键不发消息', function () {
    takeMessages();
    fire(doc, 'keydown', { key: 'x' });
    assertEqual(takeMessages().length, 0, '消息数量');
  });

  // 5. 空撤销栈：只记录 log，不应崩溃或误发 save。
  runTest('keydown/meta+Z：空历史安全退回', function () {
    takeMessages();
    fire(doc, 'keydown', { key: 'z', metaKey: true });
    var list = takeMessages();
    var logs = messagesOfType(list, 'log');
    assert(logs.length >= 1, '应记录 log 消息');
    assert(/undo skipped/.test(logs[logs.length - 1].message || ''), 'log 应说明撤销被跳过');
    assertEqual(messagesOfType(list, 'save').length, 0, '不应误发 save');
  });
}
