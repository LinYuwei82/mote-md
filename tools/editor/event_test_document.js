function DocumentShim() {
  this._listeners = {};
  this.ownerDocument = null;
  this.tagName = '#document';
  this.nodeName = '#document';
  this.nodeType = 9;
  this.nodeValue = null;
  this.parentNode = null;
  this._children = [];
  this._attrs = {};
  this._text = '';
  this._html = '';
  this._byId = {};
  this.activeElement = null;
  this.fonts = null;          // 故意不提供：字体分支在垫片里跳过
  this.documentElement = new Element('html', this);
  this.head = new Element('head', this);
  this.body = new Element('body', this);
  this.documentElement.appendChild(this.head);
  this.documentElement.appendChild(this.body);
  this._children.push(this.documentElement);
  this.documentElement.parentNode = this;
}

DocumentShim.prototype = Object.create(Element.prototype);
DocumentShim.prototype.constructor = DocumentShim;

DocumentShim.prototype.createElement = function (tag) {
  return new Element(tag, this);
};

DocumentShim.prototype.createTextNode = function (text) {
  return new TextNode(text, this);
};

DocumentShim.prototype.createDocumentFragment = function () {
  return new DocumentFragment(this);
};

// 编辑器恢复光标时会遍历文本节点；垫片只实现 SHOW_TEXT 的前序 DFS。
DocumentShim.prototype.createTreeWalker = function (root, whatToShow) {
  var showText = !whatToShow || !!(whatToShow & 4);
  var stack = [root];
  return {
    nextNode: function () {
      while (stack.length) {
        var node = stack.pop();
        if (node !== root && showText && node.nodeType === 3)
          return node;
        if (node._children && node._children.length) {
          for (var i = node._children.length - 1; i >= 0; i--)
            stack.push(node._children[i]);
        }
      }
      return null;
    }
  };
};

DocumentShim.prototype.getElementById = function (id) {
  if (Object.prototype.hasOwnProperty.call(this._byId, id))
    return this._byId[id];
  var all = this.querySelectorAll('#' + id);
  return all.length ? all[0] : null;
};

DocumentShim.prototype.createRange = function () {
  return new RangeShim(this);
};

DocumentShim.prototype.getSelection = function () {
  if (!this._selection)
    this._selection = new SelectionShim();
  return this._selection;
};

DocumentShim.prototype.execCommand = function () {
  return false;
};

DocumentShim.prototype.hasFocus = function () {
  return !!this.activeElement;
};

function RangeShim(doc) {
  this.ownerDocument = doc;
  this.startContainer = null;
  this.startOffset = 0;
  this.endContainer = null;
  this.endOffset = 0;
  this.collapsed = true;
}

RangeShim.prototype.selectNodeContents = function (node) {
  this.startContainer = node;
  this.endContainer = node;
  this.startOffset = 0;
  this.endOffset = node && node._children ? node._children.length : 0;
  this.collapsed = false;
};

RangeShim.prototype.setStart = function (node, offset) {
  this.startContainer = node;
  this.startOffset = offset;
  this.collapsed = this.startContainer === this.endContainer
    && this.startOffset === this.endOffset;
};

RangeShim.prototype.setEnd = function (node, offset) {
  this.endContainer = node;
  this.endOffset = offset;
  this.collapsed = this.startContainer === this.endContainer
    && this.startOffset === this.endOffset;
};

RangeShim.prototype.collapse = function () {
  this.endContainer = this.startContainer;
  this.endOffset = this.startOffset;
  this.collapsed = true;
};

RangeShim.prototype.cloneRange = function () {
  var copy = new RangeShim(this.ownerDocument);
  copy.startContainer = this.startContainer;
  copy.startOffset = this.startOffset;
  copy.endContainer = this.endContainer;
  copy.endOffset = this.endOffset;
  copy.collapsed = this.collapsed;
  return copy;
};

RangeShim.prototype.toString = function () {
  return '';
};

RangeShim.prototype.cloneContents = function () {
  return new DocumentFragment(this.ownerDocument);
};

RangeShim.prototype.intersectsNode = function () {
  return false;
};

RangeShim.prototype.getBoundingClientRect = function () {
  return { top: 0, left: 0, right: 0, bottom: 0, width: 0, height: 0 };
};

function SelectionShim() {
  this.rangeCount = 0;
  this.isCollapsed = true;
  this.anchorNode = null;
  this.anchorOffset = 0;
  this.focusNode = null;
  this.focusOffset = 0;
  this._range = null;
}

SelectionShim.prototype.removeAllRanges = function () {
  this.rangeCount = 0;
  this.isCollapsed = true;
  this.anchorNode = null;
  this.anchorOffset = 0;
  this.focusNode = null;
  this.focusOffset = 0;
  this._range = null;
};

SelectionShim.prototype.addRange = function (range) {
  this._range = range || null;
  this.rangeCount = this._range ? 1 : 0;
  this.isCollapsed = this._range ? !!this._range.collapsed : true;
  this.anchorNode = this._range ? this._range.startContainer : null;
  this.anchorOffset = this._range ? this._range.startOffset : 0;
  this.focusNode = this._range ? this._range.endContainer : null;
  this.focusOffset = this._range ? this._range.endOffset : 0;
};

SelectionShim.prototype.getRangeAt = function (index) {
  if (!this._range)
    throw new Error('DOM 垫片没有真实选区，请先补充 Selection 桩件');
  return this._range;
};

SelectionShim.prototype.toString = function () {
  return '';
};

function WindowShim(doc) {
  this._listeners = {};
  this.document = doc;
  this.innerWidth = 1280;
  this.innerHeight = 800;
  this.devicePixelRatio = 1;
  this.pageYOffset = 0;
  this.scrollY = 0;
  this.scrollX = 0;
  this.MOTE_INLINE_PROTO = undefined;
  this.MOTE_PERF = false;
  this.performance = { now: now };
  this.webkit = {
    messageHandlers: {
      mote: {
        postMessage: function (message) {
          MESSAGES.push(JSON.parse(JSON.stringify(message)));
        }
      }
    }
  };
}

WindowShim.prototype.addEventListener = addEventListener;
WindowShim.prototype.removeEventListener = removeEventListener;
WindowShim.prototype.dispatchEvent = dispatchEvent;

WindowShim.prototype.getSelection = function () {
  return this.document.getSelection();
};

WindowShim.prototype.getComputedStyle = function () {
  return makeStyle();
};

WindowShim.prototype.scrollTo = function (x, y) {
  this.scrollX = Number(x) || 0;
  this.scrollY = Number(y) || 0;
  this.pageYOffset = this.scrollY;
};

WindowShim.prototype.scrollBy = function () {};
WindowShim.prototype.focus = function () {};
WindowShim.prototype.alert = function () {};

/* ------------------------- 环境装配 ------------------------- */
