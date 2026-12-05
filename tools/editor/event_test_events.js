var clock = 0;
var timerSeq = 0;
var timers = [];

function now() {
  return clock;
}

function shimSetTimeout(fn, delay) {
  var id = ++timerSeq;
  timers.push({
    id: id,
    at: clock + Math.max(0, Number(delay) || 0),
    fn: fn,
    cancelled: false
  });
  return id;
}

function shimClearTimeout(id) {
  for (var i = 0; i < timers.length; i++) {
    if (timers[i].id === id)
      timers[i].cancelled = true;
  }
}

// 按虚拟时间顺序执行当前所有待触发回调；回调里新排的定时器也会被处理。
// 上限用于兜住意外自循环，正常路径不会触发。
function flushTimers(limit) {
  var guard = 0;
  var max = limit || 5000;
  for (;;) {
    var next = null;
    for (var i = 0; i < timers.length; i++) {
      var item = timers[i];
      if (item.cancelled)
        continue;
      if (!next || item.at < next.at || (item.at === next.at && item.id < next.id))
        next = item;
    }
    if (!next)
      return;
    next.cancelled = true;
    clock = next.at;
    if (typeof next.fn === 'function')
      next.fn();
    if (++guard > max)
      throw new Error('定时器队列疑似自循环，已执行 ' + max + ' 步');
  }
}

/* ------------------------- DOM 垫片 ------------------------- */

var MESSAGES = [];

function makeStyle() {
  var style = {
    setProperty: function (name, value) { style[name] = String(value); },
    removeProperty: function (name) { delete style[name]; },
    getPropertyValue: function (name) {
      return style[name] === undefined ? '' : String(style[name]);
    }
  };
  return style;
}

function ShimEvent(type, options) {
  options = options || {};
  this.type = type;
  this.bubbles = options.bubbles !== false;
  this.cancelable = options.cancelable !== false;
  this.defaultPrevented = false;
  this.target = null;
  this.currentTarget = null;
  this.timeStamp = now();
  this._stop = false;
  this._stopImmediate = false;
}

ShimEvent.prototype.preventDefault = function () {
  if (this.cancelable)
    this.defaultPrevented = true;
};

ShimEvent.prototype.stopPropagation = function () {
  this._stop = true;
};

ShimEvent.prototype.stopImmediatePropagation = function () {
  this._stop = true;
  this._stopImmediate = true;
};

function addEventListener(type, fn, options) {
  if (typeof fn !== 'function')
    return;
  var capture = options === true || !!(options && options.capture);
  var list = this._listeners[type] || (this._listeners[type] = []);
  for (var i = 0; i < list.length; i++) {
    if (list[i].fn === fn && list[i].capture === capture)
      return;
  }
  list.push({ fn: fn, capture: capture });
}

function removeEventListener(type, fn, options) {
  var capture = options === true || !!(options && options.capture);
  var list = this._listeners[type];
  if (!list)
    return;
  for (var i = 0; i < list.length; i++) {
    if (list[i].fn === fn && list[i].capture === capture) {
      list.splice(i, 1);
      return;
    }
  }
}

function invokeListeners(node, event, captureOnly) {
  var list = node._listeners && node._listeners[event.type];
  if (!list)
    return;
  var snapshot = list.slice();
  for (var i = 0; i < snapshot.length; i++) {
    var item = snapshot[i];
    if (captureOnly !== null && item.capture !== captureOnly)
      continue;
    event.currentTarget = node;
    item.fn.call(node, event);
    if (event._stopImmediate)
      return;
  }
}

function dispatchEvent(event) {
  if (!event || typeof event.type !== 'string')
    throw new Error('dispatchEvent 需要带 type 的事件对象');
  event.target = this;
  var path = [];
  for (var node = this; node; node = node.parentNode)
    path.push(node);

  // 捕获：从最外层向内（不含目标）
  for (var i = path.length - 1; i > 0 && !event._stop; i--)
    invokeListeners(path[i], event, true);

  // 目标阶段：捕获与非捕获监听器都执行
  if (!event._stop)
    invokeListeners(path[0], event, null);

  // 冒泡：从目标的父级向外
  for (var j = 1; j < path.length && !event._stop; j++)
    invokeListeners(path[j], event, false);

  event.currentTarget = null;
  return !event.defaultPrevented;
}

function matchesSimple(el, token) {
  token = String(token).trim();
  if (!token)
    return false;
  if (token === '*')
    return el.nodeType === 1;
  if (token.charAt(0) === ':')
    return false;   // 骨架不支持 :scope 等伪类
  var parsed = /^([A-Za-z][A-Za-z0-9-]*)?((?:[.#][A-Za-z0-9_-]+)*)$/.exec(token);
  if (!parsed)
    return false;
  if (parsed[1] && el.tagName !== parsed[1].toUpperCase())
    return false;
  var rest = parsed[2];
  var re = /([.#])([A-Za-z0-9_-]+)/g;
  var hit;
  while ((hit = re.exec(rest))) {
    if (hit[1] === '#') {
      if (el.id !== hit[2])
        return false;
    } else if (!el.classList.contains(hit[2])) {
      return false;
    }
  }
  return true;
}

function matchesSelector(el, selector) {
  var parts = String(selector).split(',');
  for (var i = 0; i < parts.length; i++) {
    if (matchesSimple(el, parts[i]))
      return true;
  }
  return false;
}

function isElementNode(node) {
  return !!node && node.nodeType === 1;
}
