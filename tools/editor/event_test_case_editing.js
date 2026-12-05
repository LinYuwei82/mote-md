function registerEditingAndViewTests(ctx) {
  var doc = ctx.doc;
  var editor = ctx.editor;
  var mote = ctx.mote;

  // 6. 编辑输入：input 事件同步 dataset.raw，延迟合并后回传 dirty + stats。
  runTest('input/block：同步原文并回传 dirty/stats', function () {
    takeMessages();
    var block = doc.createElement('div');
    block.className = 'block';
    block.dataset.raw = 'a';
    block.setAttribute('contenteditable', 'true');
    block.textContent = 'ab';
    editor.appendChild(block);

    fire(block, 'input', {});
    flushTimers(200);

    var list = takeMessages();
    var dirty = messagesOfType(list, 'dirty');
    var stats = messagesOfType(list, 'stats');
    assert(dirty.length >= 1, '应有 dirty 消息');
    assertEqual(dirty[dirty.length - 1].value, true, 'dirty.value');
    assert(stats.length >= 1, '应有 stats 消息');
    assertEqual(stats[stats.length - 1].words, 1, 'stats.words');
    assertEqual(block.dataset.raw, 'ab', 'dataset.raw 应与输入同步');
  });

  // 7. 链接点击：Cmd/Ctrl+Click 交给外壳打开，不在 WebView 内导航。
  runTest('click/link+meta：回传 openLink', function () {
    takeMessages();
    var block = doc.createElement('div');
    block.className = 'block';
    editor.appendChild(block);
    var anchor = doc.createElement('a');
    anchor.className = 'md-link';
    anchor.setAttribute('data-href', 'https://example.com/doc');
    anchor.textContent = '文档';
    block.appendChild(anchor);

    var event = fire(anchor, 'click', { metaKey: true });
    var list = takeMessages();
    assertEqual(messagesOfType(list, 'openLink').length, 1, 'openLink 数量');
    assertEqual(list[0].type, 'openLink', '消息类型');
    assertEqual(list[0].href, 'https://example.com/doc', 'openLink.href');
    assert(event.defaultPrevented, '链接点击应 preventDefault');
  });

  // 8. 模式切换：源码 ↔ 渲染态，body class、textarea 与 view 消息都要同步。
  runTest('mode/toggleSource：切换源码模式并回传 view', function () {
    var text = 'a\n\nb';
    mote.setMarkdown(text);
    takeMessages();

    mote.toggleSource();
    var list = takeMessages();
    var state = mote.state();
    var views = messagesOfType(list, 'view');
    assertEqual(state.mode, 'source', 'state.mode');
    assert(doc.body.classList.contains('source-mode'), 'body 应带 source-mode');
    assertEqual(doc.getElementById('source').value, text, 'source.value');
    assert(views.length >= 1, '应回传 view 消息');
    assertEqual(views[views.length - 1].source, true, 'view.source');

    mote.toggleSource();
    state = mote.state();
    assertEqual(state.mode, 'wysiwyg', 'state.mode 切回');
    assert(!doc.body.classList.contains('source-mode'), 'body 不应带 source-mode');
    var blocks = editor.children;
    assertEqual(blocks.length, 2, '块数');
    assertEqual(blocks[0].dataset.raw, 'a', '首块原文');
    assertEqual(blocks[1].dataset.raw, 'b', '次块原文');
    takeMessages();
  });

  // 9. 缩放：步进 + 上下限夹取，并同步字号与 view.zoom。
  runTest('zoom/zoomBy：步进、夹取并回传 view', function () {
    mote.resetZoom();
    takeMessages();

    mote.zoomBy(1);
    var list = takeMessages();
    var views = messagesOfType(list, 'view');
    assertEqual(mote.state().zoom, 1.1, 'state.zoom');
    assertEqual(doc.documentElement.style.fontSize, '18.15px', 'font-size');
    assert(views.length >= 1, '应回传 view 消息');
    assertEqual(views[views.length - 1].zoom, 1.1, 'view.zoom');

    mote.zoomBy(100);
    assertEqual(mote.state().zoom, 2.6, '上限');
    mote.zoomBy(-100);
    assertEqual(mote.state().zoom, 0.6, '下限');
    mote.resetZoom();
    assertEqual(mote.state().zoom, 1, '复位');
    takeMessages();
  });
}
