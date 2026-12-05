  var Cross = (function crossModule() {
  var crossSel = null;        // { anchor, focus, goalX }，整篇绝对字符偏移
  var crossLayer = null;      // 覆盖层（position:absolute，挂在 body）
  var crossAnnounced = false; // 与外壳同步的「是否有跨块选区」状态
  var dragCross = null;       // { anchor, el, x, y, goalX }
  var dragScrollTimer = 0;
  var CrossRange = (function crossRangeModule() {
  function dropCrossLayer() {
    if (crossLayer && crossLayer.parentNode)
      crossLayer.parentNode.removeChild(crossLayer);
    crossLayer = null;
  }

  function ensureCrossLayer() {
    if (!crossLayer) {
      crossLayer = document.createElement('div');
      crossLayer.id = 'cross-layer';
      crossLayer.setAttribute('aria-hidden', 'true');
      document.body.appendChild(crossLayer);
    }
    return crossLayer;
  }

  // 状态变化才回报：macOS 菜单的复制/剪切在折叠选区下会被 WebKit 判成「不可
  // 复制」，需要外壳改走 EditorController::clipboardCommand 这条回路。
  function announceCross() {
    var active = !!crossSel;
    if (active === crossAnnounced)
      return;
    crossAnnounced = active;
    Util.post({ type: 'crossSelection', active: active });
  }

  function clearCrossSelection() {
    if (!crossSel)
      return;
    crossSel = null;
    dropCrossLayer();
    announceCross();
  }

  // 第 index 块在整篇里的字符长度与起点（与撤销栈同一口径）
  function blockAbsoluteSpan(blocks, gaps, index) {
    var base = DocumentModel.blockStartOffset(blocks, gaps, index);
    return { base: base, stop: base + blocks[index].length };
  }

  // 区间里是否真的有块正文：块间空白处投点得到的「只跨过空行」区间画不出任何
  // 高亮，扩展时要跳过这种落点，继续往下一可视行找。
  function crossRangeCoversText(from, to) {
    var blocks = DocumentModel.collectBlocks();
    var gaps = DocumentModel.collectGaps();
    var base = 0;
    for (var i = 0; i < blocks.length && base < to; i++) {
      var span = blockAbsoluteSpan(blocks, gaps, i);
      base = span.base;
      if (span.stop > span.base
          && Math.min(to, span.stop) > Math.max(from, span.base))
        return true;
      base = span.stop;
    }
    return false;
  }

  function absoluteOf(el, node, offset) {
    var list = BlockParse.blockList();
    var index = list.indexOf(el);
    if (index < 0)
      return null;
    var blocks = DocumentModel.collectBlocks();
    var gaps = DocumentModel.collectGaps();
    return DocumentModel.blockStartOffset(blocks, gaps, index) + rawOffsetAtPoint(el, node, offset);
  }

  // 块内某个 DOM 点 → 块内 raw 偏移（代码块补上围栏前缀）
  function rawOffsetAtPoint(el, node, offset) {
    var scope = Navigation.navScope(el) || el;
    var prefix = document.createRange();
    prefix.selectNodeContents(scope);
    try {
      prefix.setEnd(node, offset);
    } catch (error) {
      return 0;
    }
    return prefix.toString().length + (LayoutCode.isCodeBlock(el) ? LayoutCode.codePrefixLength(el) : 0);
  }

  // 块内 raw 区间 → Range。分隔线没有可量测的文字，原型里不画它的高亮。
  function crossBlockRange(el, start, end) {
    if (!el || el.classList.contains('hr'))
      return null;
    var scope = Navigation.navScope(el);
    if (!scope)
      return null;
    var prefix = LayoutCode.isCodeBlock(el) ? LayoutCode.codePrefixLength(el) : 0;
    var limit = scope.textContent.length;
    var from = Math.max(0, Math.min(start - prefix, limit));
    var to = Math.max(0, Math.min(end - prefix, limit));
    if (to <= from)
      return null;
    var a = CaretOffset.locateOffset(scope, from);
    var b = CaretOffset.locateOffset(scope, to);
    var range = document.createRange();
    try {
      range.setStart(a.node, a.offset);
      range.setEnd(b.node, b.offset);
    } catch (error) {
      return null;
    }
    return range;
  }

  return {
    dropCrossLayer: dropCrossLayer,
    ensureCrossLayer: ensureCrossLayer,
    announceCross: announceCross,
    clearCrossSelection: clearCrossSelection,
    blockAbsoluteSpan: blockAbsoluteSpan,
    crossRangeCoversText: crossRangeCoversText,
    absoluteOf: absoluteOf,
    rawOffsetAtPoint: rawOffsetAtPoint,
    crossBlockRange: crossBlockRange
  };
  })();

  var CrossPaint = (function crossPaintModule() {
  // 逐块切开绝对区间取客户矩形，画成覆盖层色块（不插入任何正文节点）
  function paintCrossSelection() {
    if (!crossSel) {
      CrossRange.dropCrossLayer();
      return;
    }
    var from = Math.min(crossSel.anchor, crossSel.focus);
    var to = Math.max(crossSel.anchor, crossSel.focus);
    if (from === to) {
      CrossRange.dropCrossLayer();
      return;
    }
    var blocks = DocumentModel.collectBlocks();
    var gaps = DocumentModel.collectGaps();
    var list = BlockParse.blockList();
    var layer = CrossRange.ensureCrossLayer();
    while (layer.firstChild)
      layer.removeChild(layer.firstChild);
    var base = 0;
    for (var i = 0; i < blocks.length && base < to; i++) {
      var span = CrossRange.blockAbsoluteSpan(blocks, gaps, i);
      base = span.base;
      var lo = Math.max(from, span.base);
      var hi = Math.min(to, span.stop);
      if (hi > lo) {
        var range = CrossRange.crossBlockRange(list[i], lo - span.base, hi - span.base);
        var rects = range ? range.getClientRects() : [];
        for (var r = 0; r < rects.length; r++) {
          if (rects[r].width <= 0.5 || rects[r].height <= 0.5)
            continue;
          var box = document.createElement('div');
          box.className = 'cross-hit';
          box.style.left = (rects[r].left + window.scrollX) + 'px';
          box.style.top = (rects[r].top + window.scrollY) + 'px';
          box.style.width = rects[r].width + 'px';
          box.style.height = rects[r].height + 'px';
          layer.appendChild(box);
        }
      }
      base = span.stop;
    }
  }

  // 投点是否落在可编辑正文里：行号栏、语言徽标与工具条都不是正文
  function crossHitNodeOk(el, node) {
    if (!node || !Navigation.pointInNavScope(el, node))
      return false;
    var host = node.nodeType === 1 ? node : node.parentNode;
    if (host && host.closest && host.closest('.gutter, .code-lang, .code-tools'))
      return false;
    return true;
  }

  function blockAtAbsolute(abs) {
    var blocks = DocumentModel.collectBlocks();
    var gaps = DocumentModel.collectGaps();
    var at = EditingSnapshot.locateBlock(blocks, gaps, abs);
    return { el: BlockParse.blockList()[at.index] || null, index: at.index, start: at.start };
  }

  // 量某个 DOM 点旁边那个字符的矩形（WebKit 的折叠 Range 常是 0×0）。
  // 用来判断投点是否真的换了一可视行，而不是同一行内横向漂移。
  function pointCharRect(node, offset, forward) {
    if (!node || node.nodeType !== 3 || !node.nodeValue.length)
      return null;
    var index = forward
      ? Math.min(offset, node.nodeValue.length - 1)
      : Math.max(0, offset - 1);
    var range = document.createRange();
    try {
      range.setStart(node, index);
      range.setEnd(node, index + 1);
    } catch (error) {
      return null;
    }
    var rects = range.getClientRects();
    for (var i = 0; i < rects.length; i++) {
      if (rects[i].height > 0.5)
        return rects[i];
    }
    return null;
  }

  // 从焦点光标往 up/down 走一可视行。优先按目标列投点（caretRangeFromPoint），
  // 投不到（块间空白比一行宽、目标在视口外）时退到相邻块的首/末行。
  function moveCrossFocus(up) {
    if (!crossSel)
      return false;
    var at = blockAtAbsolute(crossSel.focus);
    var el = at.el;
    if (!el)
      return false;
    var caret = Navigation.caretRectOfSelection();
    var line = caret || Navigation.contentEdgeRect(el, up);
    if (!line)
      return false;
    var height = line.height || 20;
    var x = typeof crossSel.goalX === 'number' ? crossSel.goalX : line.left;
    var startY = up ? line.top : line.bottom;
    // 块上下有内边距/外边距（代码块尤其高）：投点要够远才能落到下一块的正文行
    var limit = Math.max(32, height * 5);
    var hit = null;
    if (document.caretRangeFromPoint) {
      for (var d = 1; d <= limit; d += 2) {
        var probe = document.caretRangeFromPoint(x, up ? startY - d : startY + d);
        if (!probe)
          continue;
        var node = probe.startContainer;
        var target = CaretCode.blockOf(node);
        if (!target || !crossHitNodeOk(target, node))
          continue;
        var abs = CrossRange.absoluteOf(target, node, probe.startOffset);
        // 只认「按方向真正前进」的落点：块内边距里投点会得到更靠后的坐标，
        // 反向落点会让选区原地打转
        if (abs === null || (up ? abs >= crossSel.focus : abs <= crossSel.focus))
          continue;
        // 同一可视行内的投点只是横向漂移（行尾/行首），不算换行
        var charRect = pointCharRect(node, probe.startOffset, !up);
        if (charRect && (up ? charRect.bottom > line.top + 1 : charRect.top < line.bottom - 1))
          continue;
        // 块间空白处的投点只会得到「跨过空行」的区间，画不出高亮：继续往下找
        if (!CrossRange.crossRangeCoversText(crossSel.focus, abs))
          continue;
        hit = { el: target, range: probe, abs: abs };
        break;
      }
    }
    if (!hit) {
      var next = up ? el.previousElementSibling : el.nextElementSibling;
      while (next && !(next.classList && next.classList.contains('block')))
        next = up ? next.previousElementSibling : next.nextElementSibling;
      if (!next)
        return false;
      next.focus();   // 视口外时由焦点滚动带进视野
      Navigation.placeCaretInBlock(next, up, x);
      var selection = window.getSelection();
      if (!selection.rangeCount)
        return false;
      var settled = selection.getRangeAt(0);
      var settledAbs = CrossRange.absoluteOf(next, settled.startContainer, settled.startOffset);
      if (settledAbs === null)
        return false;
      hit = { el: next, range: settled.cloneRange(), abs: settledAbs };
    }
    if (document.activeElement !== hit.el)
      hit.el.focus();
    var range = window.getSelection();
    range.removeAllRanges();
    range.addRange(hit.range);
    crossSel.focus = hit.abs;
    return true;
  }

  // Shift+↑/↓：块首/块尾才升级成跨块选区；升级后一直由这里接管，直到清除
  function extendCrossSelection(el, up) {
    if (ViewState.mode() !== 'wysiwyg' || !el.classList.contains('editing'))
      return false;
    var selection = window.getSelection();
    if (!selection || !selection.rangeCount)
      return false;
    var range = selection.getRangeAt(0);
    if (!crossSel) {
      var caret = Navigation.caretRectOfSelection();
      if (!Navigation.caretAtBlockEdge(el, up, caret))
        return false;
      var index = BlockParse.blockList().indexOf(el);
      if (index < 0)
        return false;
      var blocks = DocumentModel.collectBlocks();
      var gaps = DocumentModel.collectGaps();
      var base = DocumentModel.blockStartOffset(blocks, gaps, index);
      var anchorAbs, focusAbs;
      if (range.collapsed) {
        anchorAbs = focusAbs = base + CrossRange.rawOffsetAtPoint(el, range.startContainer, range.startOffset);
      } else {
        // 原生单块选区升格：锚点取 anchor 端，焦点取 focus 端；随后把原生选区
        // 收成焦点处的折叠光标，高亮整段交给覆盖层
        anchorAbs = base + CrossRange.rawOffsetAtPoint(el, selection.anchorNode, selection.anchorOffset);
        focusAbs = base + CrossRange.rawOffsetAtPoint(el, selection.focusNode, selection.focusOffset);
        var collapsed = document.createRange();
        try {
          collapsed.setStart(selection.focusNode, selection.focusOffset);
          collapsed.collapse(true);
          selection.removeAllRanges();
          selection.addRange(collapsed);
        } catch (error) { /* ignore */ }
        caret = Navigation.caretRectOfSelection();
      }
      crossSel = {
        anchor: anchorAbs,
        focus: focusAbs,
        goalX: caret ? caret.left : null
      };
    }
    moveCrossFocus(up);
    if (crossSel.anchor === crossSel.focus)
      CrossRange.clearCrossSelection();
    else
      paintCrossSelection();
    CrossRange.announceCross();
    return true;
  }

  return {
    paintCrossSelection: paintCrossSelection,
    crossHitNodeOk: crossHitNodeOk,
    extendCrossSelection: extendCrossSelection
  };
  })();

  var CrossStep = (function crossStepModule() {
  // 可编辑长度：代码块的围栏前缀与收尾围栏都不可编辑，只算正文
  function crossEditableLength(el, raw) {
    if (!el || !LayoutCode.isCodeBlock(el))
      return raw.length;
    var code = LayoutCode.codeEl(el);
    return LayoutCode.codePrefixLength(el) + (code ? code.textContent.length : 0);
  }

  // 整篇绝对偏移按字符左右步进。块内逐字走；越过块间空行时直接落到相邻块的
  // 端点上——空行本身画不出高亮，停在空行里等同于原地不动。代码块两端还要
  // 跳过不可编辑的围栏，否则光标会在围栏里空走好几下。
  function crossStepTarget(abs, dir) {
    var blocks = DocumentModel.collectBlocks();
    var gaps = DocumentModel.collectGaps();
    var list = BlockParse.blockList();
    var base = 0;
    for (var i = 0; i < blocks.length; i++) {
      var gap = DocumentModel.gapBefore(gaps, i);
      base += gap;
      var stop = base + blocks[i].length;
      var visible = crossEditableLength(list[i], blocks[i]);
      if (abs < base) {
        // 落在块前空行：向左归到上一块末尾，向右归到本块开头
        if (dir < 0)
          return i > 0 ? crossPrevEnd(blocks, gaps, list, i) : null;
        return base;
      }
      if (abs > stop) {
        base = stop;
        continue;
      }
      // 表格整块交给按格步进：| 标记与对齐行都不可编辑
      if (list[i] && list[i].classList.contains('table')) {
        var tableTarget = TableCross.crossStepInTable(list[i], abs, dir);
        if (tableTarget !== null)
          return tableTarget;
        return dir < 0 ? crossPrevEnd(blocks, gaps, list, i)
          : (i + 1 < blocks.length ? stop + DocumentModel.gapBefore(gaps, i + 1) : null);
      }
      if (dir < 0) {
        // 围栏前缀不可编辑：停在正文行首时直接跨到上一块末尾
        if (LayoutCode.isCodeBlock(list[i]) && abs <= base + LayoutCode.codePrefixLength(list[i]))
          return i > 0 ? crossPrevEnd(blocks, gaps, list, i) : null;
        // 收尾围栏不可编辑：归到正文末尾
        if (abs > base + visible)
          return base + visible;
        if (abs > base)
          return abs - 1;
        if (i === 0)
          return null;
        // 行首：退到上一块末尾；块间没有空行时两个端点重合，再退一个字
        return gap > 0 ? crossPrevEnd(blocks, gaps, list, i) : abs - 1;
      }
      if (abs < base + visible)
        return abs + 1;
      if (i + 1 >= blocks.length)
        return null;
      var nextGap = DocumentModel.gapBefore(gaps, i + 1);
      return nextGap > 0 ? stop + nextGap : abs + 1;
    }
    return null;
  }

  // 第 index 块之前那一块的可编辑末尾
  function crossPrevEnd(blocks, gaps, list, index) {
    var prev = index - 1;
    if (prev < 0)
      return null;
    var start = DocumentModel.blockStartOffset(blocks, gaps, prev);
    return start + crossEditableLength(list[prev], blocks[prev]);
  }

  // 表格块的可编辑核心：首格可见起点 / 末格可见终点（块内 raw 偏移）。块首的
  // | 标记与隐藏的对齐行都不可编辑，光标不能停在它们里面
  function tableCoreOffsets(el) {
    var cells = RenderBlocks.tableCellList(el);
    var first = null;
    var last = null;
    for (var i = 0; i < cells.length; i++) {
      var nodes = MarkerCaret.editableTextNodes(cells[i]);
      if (!nodes.length)
        continue;
      if (!first)
        first = nodes[0];
      last = nodes[nodes.length - 1];
    }
    if (!first)
      return null;
    return {
      start: CrossRange.rawOffsetAtPoint(el, first, 0),
      end: CrossRange.rawOffsetAtPoint(el, last, last.nodeValue.length)
    };
  }

  // 表格块里每格可见文本在整篇里的连续区间（空格子不参与）
  function tableVisibleSpans(el) {
    var cells = RenderBlocks.tableCellList(el);
    var spans = [];
    for (var i = 0; i < cells.length; i++) {
      var nodes = MarkerCaret.editableTextNodes(cells[i]);
      if (!nodes.length)
        continue;
      var total = 0;
      for (var n = 0; n < nodes.length; n++)
        total += nodes[n].nodeValue.length;
      if (!total)
        continue;
      var start = CrossRange.absoluteOf(el, nodes[0], 0);
      var end = CrossRange.absoluteOf(el, nodes[nodes.length - 1], nodes[nodes.length - 1].nodeValue.length);
      if (start === null || end === null)
        continue;
      spans.push({ start: start, end: end });
    }
    return spans;
  }

  return {
    crossEditableLength: crossEditableLength,
    crossStepTarget: crossStepTarget,
    tableCoreOffsets: tableCoreOffsets,
    tableVisibleSpans: tableVisibleSpans
  };
  })();
