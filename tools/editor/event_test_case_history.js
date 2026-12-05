function registerHistoryTests(ctx) {
  var doc = ctx.doc;
  var editor = ctx.editor;
  var mote = ctx.mote;

  // 10. 撤销/重做：输入提交后整篇快照来回恢复。
  runTest('undo/redo：输入后撤销与重做恢复整篇文本', function () {
    mote.setMarkdown('a');
    takeMessages();
    var block = editor.querySelector('.block');
    assert(block, '应挂载块');

    block.textContent = 'ab';
    fire(block, 'input', {});
    flushTimers(1000);
    takeMessages();
    assertEqual(mote.state().source, 'ab', '提交后文本');

    fire(doc, 'keydown', { key: 'z', metaKey: true });
    var list = takeMessages();
    assertEqual(mote.state().source, 'a', '撤销后文本');
    var logs = messagesOfType(list, 'log');
    assert(/undo -> index=0/.test((logs[logs.length - 1] || {}).message || ''), '撤销日志');

    fire(doc, 'keydown', { key: 'z', metaKey: true, shiftKey: true });
    takeMessages();
    assertEqual(mote.state().source, 'ab', '重做后文本');
  });

  // 11. 组合输入：会话期间屏蔽撤销快捷键，结束后恢复可用。
  runTest('composition：组合输入期间忽略撤销快捷键', function () {
    mote.setMarkdown('x');
    takeMessages();
    var block = editor.querySelector('.block');
    block.textContent = 'xy';
    fire(block, 'input', {});
    flushTimers(1000);
    takeMessages();
    assertEqual(mote.state().source, 'xy', '提交后文本');

    fire(block, 'compositionstart', {});
    takeMessages();
    fire(doc, 'keydown', { key: 'z', metaKey: true });
    var during = takeMessages();
    assertEqual(messagesOfType(during, 'log').length, 0, '组合期间不应执行撤销');
    assertEqual(mote.state().source, 'xy', '组合期间文本不变');

    fire(block, 'compositionend', {});
    takeMessages();
    fire(doc, 'keydown', { key: 'z', metaKey: true });
    takeMessages();
    assertEqual(mote.state().source, 'x', '组合结束后可撤销');
  });

  // 12. 保存基准：markSaved 后 dirty 归零，撤销离开保存点又变脏。
  runTest('dirty/markSaved：保存基准与撤销回退', function () {
    mote.setMarkdown('m');
    flushTimers(1000);
    takeMessages();
    assertEqual(mote.state().dirty, false, '载入后不脏');

    var block = editor.querySelector('.block');
    block.textContent = 'mn';
    fire(block, 'input', {});
    flushTimers(1000);
    var list = takeMessages();
    var dirty = messagesOfType(list, 'dirty');
    assertEqual(mote.state().dirty, true, '编辑后变脏');
    assertEqual(dirty[dirty.length - 1].value, true, 'dirty 消息');

    mote.markSaved(mote.state().source);
    flushTimers(1000);
    list = takeMessages();
    dirty = messagesOfType(list, 'dirty');
    assertEqual(mote.state().dirty, false, '保存后不脏');
    assertEqual(dirty[dirty.length - 1].value, false, 'dirty false 消息');

    fire(doc, 'keydown', { key: 'z', metaKey: true });
    flushTimers(1000);
    takeMessages();
    assertEqual(mote.state().source, 'm', '撤销回到保存点前');
    assertEqual(mote.state().dirty, true, '撤销后变脏');
  });
}
