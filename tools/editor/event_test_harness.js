function buildEnvironment() {
  var doc = new DocumentShim();
  var win = new WindowShim(doc);
  doc.defaultView = win;

  var ids = [
    'layout', 'toc', 'toc-title', 'toc-list', 'main', 'editor',
    'source', 'statusbar', 'status-message', 'status-stats'
  ];
  ids.forEach(function (id) {
    var tag = id === 'source' ? 'textarea' : 'div';
    var el = doc.createElement(tag);
    el.id = id;
    doc.body.appendChild(el);
    doc._byId[id] = el;
  });

  return { doc: doc, win: win };
}

function installGlobals(doc, win) {
  globalThis.window = win;
  globalThis.document = doc;
  globalThis.getComputedStyle = function () { return makeStyle(); };
  globalThis.setTimeout = shimSetTimeout;
  globalThis.clearTimeout = shimClearTimeout;
  globalThis.setInterval = function () { return 0; };
  globalThis.clearInterval = function () {};
  globalThis.requestAnimationFrame = function (callback) {
    return shimSetTimeout(function () { callback(now()); }, 16);
  };
  globalThis.cancelAnimationFrame = shimClearTimeout;
  globalThis.Node = { ELEMENT_NODE: 1, TEXT_NODE: 3, DOCUMENT_NODE: 9 };
  globalThis.NodeFilter = {
    SHOW_ELEMENT: 1,
    SHOW_TEXT: 4,
    FILTER_ACCEPT: 1,
    FILTER_REJECT: 2,
    FILTER_SKIP: 3
  };
}

function sourceText() {
  var useSrc = FORCE_FROM_SRC || exists(SRC_MANIFEST);
  if (!useSrc)
    return readText(BUNDLE);
  var manifest = JSON.parse(readText(SRC_MANIFEST));
  return (manifest.files || []).map(function (name) {
    return readText('resources/web/src/' + name);
  }).join('');
}

function loadEditor(doc, win) {
  installGlobals(doc, win);
  var source = sourceText();
  new Function(source)();
  if (!win.mote || typeof win.mote.state !== 'function')
    throw new Error('加载后 window.mote 未导出，页面脚本可能提前中止');
  return win.mote;
}

/* ------------------------- 断言与用例 ------------------------- */

var total = 0;
var passed = 0;
var failures = [];

function assert(condition, message) {
  if (!condition)
    throw new Error(message);
}

function assertEqual(actual, expected, label) {
  var a = JSON.stringify(actual);
  var b = JSON.stringify(expected);
  if (a !== b)
    throw new Error(label + '：期望 ' + b + '，实际 ' + a);
}

function takeMessages() {
  var copy = MESSAGES.slice();
  MESSAGES.length = 0;
  if (VERBOSE) {
    copy.forEach(function (message) {
      out('      消息 ' + JSON.stringify(message));
    });
  }
  return copy;
}

function fire(target, type, props) {
  var event = new ShimEvent(type);
  if (props) {
    for (var key in props)
      event[key] = props[key];
  }
  target.dispatchEvent(event);
  return event;
}

function messagesOfType(list, type) {
  return list.filter(function (message) {
    return message.type === type;
  });
}

function runTest(name, fn) {
  total++;
  try {
    fn();
    passed++;
    out('ok   ' + name);
  } catch (error) {
    failures.push({ name: name, error: error });
    failLine('FAIL ' + name);
    failLine('     ' + (error && error.stack ? error.stack : error));
  }
}
