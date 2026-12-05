function Element(tag, doc) {
  this.ownerDocument = doc || null;
  this.tagName = String(tag).toUpperCase();
  this.nodeName = this.tagName;
  this.nodeType = 1;
  this.nodeValue = null;
  this.parentNode = null;
  this._children = [];
  this._listeners = {};
  this._attrs = {};
  this._text = '';
  this._html = '';
  this._classes = [];
  this._classList = null;
  this.dataset = {};
  this.style = makeStyle();
  this.id = '';
  this.value = '';
  this.selectionStart = 0;
  this.selectionEnd = 0;
  this.scrollTop = 0;
  this.scrollLeft = 0;
  this.scrollHeight = 0;
  this.scrollWidth = 0;
  this.clientWidth = 0;
  this.clientHeight = 0;
  this.offsetWidth = 0;
  this.offsetHeight = 0;
  this.checked = false;
}

Element.prototype.addEventListener = addEventListener;
Element.prototype.removeEventListener = removeEventListener;
Element.prototype.dispatchEvent = dispatchEvent;

Object.defineProperty(Element.prototype, 'className', {
  get: function () { return this._classes.join(' '); },
  set: function (value) {
    this._classes = String(value === undefined || value === null ? '' : value)
      .split(/\s+/).filter(function (name) { return !!name; });
  }
});

Object.defineProperty(Element.prototype, 'classList', {
  get: function () {
    var el = this;
    if (!this._classList) {
      this._classList = {
        contains: function (name) { return el._classes.indexOf(name) >= 0; },
        add: function () {
          for (var i = 0; i < arguments.length; i++) {
            if (el._classes.indexOf(arguments[i]) < 0)
              el._classes.push(arguments[i]);
          }
        },
        remove: function () {
          for (var i = 0; i < arguments.length; i++) {
            var at = el._classes.indexOf(arguments[i]);
            if (at >= 0)
              el._classes.splice(at, 1);
          }
        },
        toggle: function (name, force) {
          var has = el._classes.indexOf(name) >= 0;
          var want = force === undefined ? !has : !!force;
          if (want && !has)
            el._classes.push(name);
          else if (!want && has)
            el._classes.splice(el._classes.indexOf(name), 1);
          return want;
        },
        item: function (index) { return el._classes[index] || null; },
        get length() { return el._classes.length; },
        toString: function () { return el._classes.join(' '); }
      };
    }
    return this._classList;
  }
});

Object.defineProperty(Element.prototype, 'children', {
  get: function () { return this._children.filter(isElementNode); }
});

Object.defineProperty(Element.prototype, 'childNodes', {
  get: function () { return this._children.slice(); }
});

Object.defineProperty(Element.prototype, 'firstChild', {
  get: function () { return this._children[0] || null; }
});

Object.defineProperty(Element.prototype, 'lastChild', {
  get: function () { return this._children[this._children.length - 1] || null; }
});

Object.defineProperty(Element.prototype, 'firstElementChild', {
  get: function () { return this.children[0] || null; }
});

Object.defineProperty(Element.prototype, 'lastElementChild', {
  get: function () {
    var kids = this.children;
    return kids[kids.length - 1] || null;
  }
});

Object.defineProperty(Element.prototype, 'nextSibling', {
  get: function () {
    if (!this.parentNode)
      return null;
    var list = this.parentNode._children;
    var at = list.indexOf(this);
    return at >= 0 ? (list[at + 1] || null) : null;
  }
});

Object.defineProperty(Element.prototype, 'previousSibling', {
  get: function () {
    if (!this.parentNode)
      return null;
    var list = this.parentNode._children;
    var at = list.indexOf(this);
    return at > 0 ? list[at - 1] : null;
  }
});

Object.defineProperty(Element.prototype, 'parentElement', {
  get: function () {
    return this.parentNode && this.parentNode.nodeType === 1 ? this.parentNode : null;
  }
});

Object.defineProperty(Element.prototype, 'isConnected', {
  get: function () {
    var node = this;
    while (node) {
      if (node.nodeType === 9)
        return true;
      node = node.parentNode;
    }
    return false;
  }
});

Object.defineProperty(Element.prototype, 'textContent', {
  get: function () {
    if (this._children.length) {
      return this._children.map(function (child) {
        return child.textContent;
      }).join('');
    }
    return this._text;
  },
  set: function (value) {
    this._children = [];
    this._html = '';
    this._text = String(value === undefined || value === null ? '' : value);
  }
});

Object.defineProperty(Element.prototype, 'innerHTML', {
  get: function () { return this._html; },
  set: function (value) {
    this._children = [];
    this._text = '';
    this._html = String(value === undefined || value === null ? '' : value);
  }
});

Element.prototype.getAttribute = function (name) {
  if (name === 'class')
    return this.className;
  if (name === 'id')
    return this.id;
  if (Object.prototype.hasOwnProperty.call(this._attrs, name))
    return this._attrs[name];
  return null;
};

Element.prototype.setAttribute = function (name, value) {
  this._attrs[name] = String(value);
  if (name === 'class')
    this.className = String(value);
  else if (name === 'id')
    this.id = String(value);
};

Element.prototype.removeAttribute = function (name) {
  delete this._attrs[name];
  if (name === 'class')
    this._classes = [];
  else if (name === 'id')
    this.id = '';
};

Element.prototype.hasAttribute = function (name) {
  if (name === 'class')
    return this._classes.length > 0;
  if (name === 'id')
    return !!this.id;
  return Object.prototype.hasOwnProperty.call(this._attrs, name);
};

Element.prototype.appendChild = function (node) {
  if (!node)
    return node;
  if (node.nodeType === 11) {   // DocumentFragment：拆开子节点依次挂上
    var kids = node._children.slice();
    for (var i = 0; i < kids.length; i++)
      this.appendChild(kids[i]);
    node._children = [];
    return node;
  }
  if (node.parentNode)
    node.parentNode.removeChild(node);
  node.parentNode = this;
  this._text = '';
  this._html = '';
  this._children.push(node);
  return node;
};

Element.prototype.insertBefore = function (node, reference) {
  if (!reference)
    return this.appendChild(node);
  if (node.parentNode)
    node.parentNode.removeChild(node);
  var at = this._children.indexOf(reference);
  node.parentNode = this;
  if (at >= 0)
    this._children.splice(at, 0, node);
  else
    this._children.push(node);
  return node;
};

Element.prototype.removeChild = function (node) {
  var at = this._children.indexOf(node);
  if (at >= 0) {
    this._children.splice(at, 1);
    node.parentNode = null;
  }
  return node;
};

Element.prototype.replaceChild = function (next, old) {
  var at = this._children.indexOf(old);
  if (at < 0)
    return old;
  if (next.parentNode)
    next.parentNode.removeChild(next);
  next.parentNode = this;
  old.parentNode = null;
  this._children[at] = next;
  return old;
};

Element.prototype.remove = function () {
  if (this.parentNode)
    this.parentNode.removeChild(this);
};

Element.prototype.contains = function (node) {
  for (var current = node; current; current = current.parentNode) {
    if (current === this)
      return true;
  }
  return false;
};

Element.prototype.matches = function (selector) {
  return matchesSelector(this, selector);
};

Element.prototype.closest = function (selector) {
  for (var node = this; node; node = node.parentNode) {
    if (node.nodeType === 1 && matchesSelector(node, selector))
      return node;
  }
  return null;
};

Element.prototype.querySelectorAll = function (selector) {
  var found = [];
  function walk(node) {
    for (var i = 0; i < node._children.length; i++) {
      var child = node._children[i];
      if (child.nodeType !== 1)
        continue;
      if (matchesSelector(child, selector))
        found.push(child);
      walk(child);
    }
  }
  walk(this);
  return found;
};

Element.prototype.querySelector = function (selector) {
  var all = this.querySelectorAll(selector);
  return all.length ? all[0] : null;
};

Element.prototype.getBoundingClientRect = function () {
  return { top: 0, left: 0, right: 0, bottom: 0, width: 0, height: 0 };
};

Element.prototype.focus = function () {
  if (this.ownerDocument)
    this.ownerDocument.activeElement = this;
};

Element.prototype.blur = function () {
  if (this.ownerDocument && this.ownerDocument.activeElement === this)
    this.ownerDocument.activeElement = null;
};

Element.prototype.setSelectionRange = function (start, end) {
  this.selectionStart = start;
  this.selectionEnd = end === undefined ? start : end;
};

Element.prototype.scrollIntoView = function () {};
Element.prototype.insertAdjacentHTML = function () {};
Element.prototype.click = function () {};

function TextNode(text, doc) {
  this.ownerDocument = doc;
  this.tagName = null;
  this.nodeName = '#text';
  this.nodeType = 3;
  this.nodeValue = String(text);
  this.textContent = String(text);
  this.parentNode = null;
}

function DocumentFragment(doc) {
  this.ownerDocument = doc;
  this.tagName = null;
  this.nodeName = '#document-fragment';
  this.nodeType = 11;
  this.nodeValue = null;
  this.parentNode = null;
  this._children = [];
  this._listeners = {};
}

DocumentFragment.prototype.appendChild = Element.prototype.appendChild;
DocumentFragment.prototype.removeChild = Element.prototype.removeChild;
