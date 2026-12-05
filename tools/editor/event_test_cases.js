function main() {
  if (!exists(SRC_MANIFEST) && !exists(BUNDLE)) {
    failLine('找不到 editor.js 或 src 清单，请在仓库根执行');
    return finish(1);
  }

  var env;
  var mote;
  try {
    env = buildEnvironment();
    mote = loadEditor(env.doc, env.win);
  } catch (error) {
    failLine('加载 editor.js 失败：' + (error && error.stack ? error.stack : error));
    return finish(1);
  }

  var ctx = { doc: env.doc, editor: env.doc.getElementById('editor'), mote: mote };
  registerShortcutTests(ctx);
  registerEditingAndViewTests(ctx);
  registerHistoryTests(ctx);
  registerTocTests(ctx);

  out('');
  out('合计：' + passed + '/' + total + ' 通过');
  if (failures.length) {
    out('');
    out('失败明细：');
    failures.forEach(function (item) {
      failLine('  - ' + item.name + '：' + (item.error && item.error.message
        ? item.error.message : item.error));
    });
    return finish(1);
  }
  return finish(0);
}
