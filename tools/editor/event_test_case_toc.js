function registerTocTests(ctx) {
  var doc = ctx.doc;
  var editor = ctx.editor;
  var mote = ctx.mote;

  // 13. 目录开关：切换 body class、生成目录项并回传 view.toc。
  runTest('toc/toggle：切换目录并回传 view.toc', function () {
    mote.setMarkdown('# 标题\n\n正文');
    takeMessages();
    assertEqual(mote.state().toc, false, '默认关闭');

    mote.toggleToc();
    var list = takeMessages();
    var views = messagesOfType(list, 'view');
    assertEqual(mote.state().toc, true, '打开');
    assertEqual(views[views.length - 1].toc, true, 'view.toc');
    assert(doc.body.classList.contains('toc-open'), 'body 应带 toc-open');
    flushTimers(1000);
    assert(doc.getElementById('toc-list').innerHTML.indexOf('toc-item') >= 0, '目录项已生成');

    mote.toggleToc();
    takeMessages();
    assertEqual(mote.state().toc, false, '关闭');
    assert(!doc.body.classList.contains('toc-open'), 'body 不应带 toc-open');
  });
}
