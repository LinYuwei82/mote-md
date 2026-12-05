  var TableCross = (function tableCrossModule() {
  // 表格块内的横向步进：格内逐字；跨格落到相邻格的首/末可见字符，绝不落进
  // | 标记或对齐行。返回 null 表示这个方向已经到表格两端，该跨出整块
  function crossStepInTable(el, abs, dir) {
    var spans = CrossStep.tableVisibleSpans(el);
    if (!spans.length)
      return null;
    if (abs < spans[0].start)
      return dir > 0 ? spans[0].start : null;
    if (abs > spans[spans.length - 1].end)
      return dir < 0 ? spans[spans.length - 1].end : null;
    for (var i = 0; i < spans.length; i++) {
      var span = spans[i];
      if (abs < span.start)
        return dir > 0 ? span.start : spans[i - 1].end;
      if (abs <= span.end) {
        if (dir < 0)
          return abs > span.start ? abs - 1 : (i > 0 ? spans[i - 1].end : null);
        return abs < span.end ? abs + 1 : (i + 1 < spans.length ? spans[i + 1].start : null);
      }
    }
    return null;
  }

  // 表格块里 raw 偏移 → 单元格可见文本里的点（不能停在 | 标记上）
  function tableCaretAt(el, offset) {
    var cells = RenderBlocks.tableCellList(el);
    for (var i = 0; i < cells.length; i++) {
      var nodes = MarkerCaret.editableTextNodes(cells[i]);
      for (var n = 0; n < nodes.length; n++) {
        var start = CrossRange.rawOffsetAtPoint(el, nodes[n], 0);
        var len = nodes[n].nodeValue.length;
        if (offset <= start + len)
          return { node: nodes[n], offset: Math.max(0, offset - start) };
      }
    }
    return null;
  }

  // 把折叠光标落到整篇绝对偏移处，返回实际落点（切块时会先 focus 触发
  // enterEdit 与滚动；表格要收进单元格可见文本，代码块要跳过围栏）
  function focusCrossAt(abs) {
    var blocks = DocumentModel.collectBlocks();
    var gaps = DocumentModel.collectGaps();
    var list = BlockParse.blockList();
    var at = EditingSnapshot.locateBlock(blocks, gaps, abs);
    var el = list[at.index];
    if (!el)
      return null;
    if (document.activeElement !== el)
      el.focus();
    var offset = Math.max(0, Math.min(at.start, blocks[at.index].length));
    if (el.classList.contains('table')) {
      var caret = tableCaretAt(el, offset);
      if (caret) {
        var range = document.createRange();
        try {
          range.setStart(caret.node, caret.offset);
          range.collapse(true);
          var selection = window.getSelection();
          selection.removeAllRanges();
          selection.addRange(range);
          var placed = CrossRange.absoluteOf(el, caret.node, caret.offset);
          if (placed !== null)
            return placed;
        } catch (error) { /* 退回块内统一落点 */ }
      }
    }
    CaretEdit.placeBlockCaret(el, offset);
    var live = window.getSelection();
    if (!live.rangeCount)
      return null;
    var settled = live.getRangeAt(0);
    var result = CrossRange.absoluteOf(el, settled.startContainer, settled.startOffset);
    return result === null ? DocumentModel.blockStartOffset(blocks, gaps, at.index) + offset : result;
  }

  function horizontalVisibleBounds(el, block) {
    var start = 0;
    var end = block.length;
    // 代码块的可视行首/行尾在围栏之内、表格首末可见字符在 | 标记之后。
    if (LayoutCode.isCodeBlock(el)) {
      start = LayoutCode.codePrefixLength(el);
      end = CrossStep.crossEditableLength(el, block);
    } else if (el.classList.contains('table')) {
      var core = CrossStep.tableCoreOffsets(el);
      if (core) {
        start = core.start;
        end = core.end;
      }
    }
    return { start: start, end: end };
  }

  function horizontalAnchor(selection, range, el, left) {
    var blocks = DocumentModel.collectBlocks();
    var gaps = DocumentModel.collectGaps();
    var list = BlockParse.blockList();
    // 看移动端（焦点）是否已经顶到块首/块尾；原生单块选区在这里一并升格。
    var focusEl = CaretCode.blockOf(selection.focusNode) || el;
    var index = list.indexOf(focusEl);
    if (index < 0)
      return null;
    var offset = CrossRange.rawOffsetAtPoint(focusEl, selection.focusNode,
      selection.focusOffset);
    var bounds = horizontalVisibleBounds(focusEl, blocks[index]);
    if (left ? offset > bounds.start : offset < bounds.end)
      return null;
    var focusAbs = DocumentModel.blockStartOffset(blocks, gaps, index) + offset;
    var anchorAbs = focusAbs;
    var collapseNative = null;
    if (!range.collapsed) {
      var anchorEl = CaretCode.blockOf(selection.anchorNode);
      var anchorIndex = anchorEl ? list.indexOf(anchorEl) : -1;
      if (anchorIndex < 0)
        return null;
      anchorAbs = DocumentModel.blockStartOffset(blocks, gaps, anchorIndex)
        + CrossRange.rawOffsetAtPoint(anchorEl, selection.anchorNode,
          selection.anchorOffset);
      // 确定要接管后才把原生选区收成焦点处的折叠光标；先收起会丢掉边界选区。
      collapseNative = document.createRange();
      try {
        collapseNative.setStart(selection.focusNode, selection.focusOffset);
        collapseNative.collapse(true);
      } catch (error) {
        return null;
      }
    }
    return { anchor: anchorAbs, focus: focusAbs, collapse: collapseNative };
  }

  // Shift+←/→：块首/块尾才升级成跨块选区；升级后逐字接管，块内横向选区仍交回原生。
  function extendCrossSelectionHorizontal(el, left) {
    if (ViewState.mode() !== 'wysiwyg' || !el.classList.contains('editing'))
      return false;
    var selection = window.getSelection();
    if (!selection || !selection.rangeCount)
      return false;
    var range = selection.getRangeAt(0);
    var start = crossSel ? null : horizontalAnchor(selection, range, el, left);
    if (!crossSel && !start)
      return false;
    var from = crossSel ? crossSel.focus : start.focus;
    var to = CrossStep.crossStepTarget(from, left ? -1 : 1);
    if (to === null)
      return false;
    if (start && start.collapse) {
      selection.removeAllRanges();
      selection.addRange(start.collapse);
    }
    var placed = focusCrossAt(to);
    if (placed === null)
      return false;
    if (!crossSel)
      crossSel = { anchor: start.anchor, focus: start.focus, goalX: null };
    crossSel.focus = placed;
    // 横向移动后原目标列无意义，上下扩展时按新光标重新取。
    crossSel.goalX = null;
    if (crossSel.anchor === crossSel.focus)
      CrossRange.clearCrossSelection();
    else
      CrossPaint.paintCrossSelection();
    CrossRange.announceCross();
    return true;
  }

  function crossBounds() {
    if (!crossSel)
      return null;
    return {
      from: Math.min(crossSel.anchor, crossSel.focus),
      to: Math.max(crossSel.anchor, crossSel.focus)
    };
  }

  // 跨块选区的纯文本：逐块裁剪后按块拼接，口径与原生复制一致
  function crossSelectionPlainText() {
    var bounds = crossBounds();
    if (!bounds || bounds.from === bounds.to)
      return '';
    var blocks = DocumentModel.collectBlocks();
    var gaps = DocumentModel.collectGaps();
    var list = BlockParse.blockList();
    var parts = [];
    var base = 0;
    for (var i = 0; i < blocks.length && base < bounds.to; i++) {
      var span = CrossRange.blockAbsoluteSpan(blocks, gaps, i);
      base = span.base;
      var lo = Math.max(bounds.from, span.base);
      var hi = Math.min(bounds.to, span.stop);
      if (hi <= lo || !list[i] || list[i].classList.contains('hr')) {
        base = span.stop;
        continue;
      }
      // 表格直接取原文切片：| 与对齐行都在 raw 里，按 DOM 片段复制会把它们
      // 当零宽标记剔掉，粘回去就不再是表格
      if (list[i].classList.contains('table')) {
        parts.push(blocks[i].slice(lo - span.base, hi - span.base));
        base = span.stop;
        continue;
      }
      var range = CrossRange.crossBlockRange(list[i], lo - span.base, hi - span.base);
      parts.push(range ? ClipboardPaste.cleanCopyFragment(range.cloneContents()) : '');
      base = span.stop;
    }
    return parts.join('\n');
  }

  // 表格单元格可见文本的整篇绝对区间；空格子没有可量测的文字，返回 null
  function tableCellAbsSpan(el, cell) {
    var nodes = MarkerCaret.editableTextNodes(cell);
    if (!nodes.length)
      return null;
    var first = nodes[0];
    var last = nodes[nodes.length - 1];
    var start = CrossRange.absoluteOf(el, first, 0);
    var end = CrossRange.absoluteOf(el, last, last.nodeValue.length);
    if (start === null || end === null)
      return null;
    return { start: start, end: end };
  }

  // 单元格里截取 [from, to)（单元格内可见文本口径）的克隆片段
  function cellClipContents(cell, from, to) {
    var nodes = MarkerCaret.editableTextNodes(cell);
    var acc = 0;
    var startNode = null, startOffset = 0, endNode = null, endOffset = 0;
    for (var i = 0; i < nodes.length && to > acc; i++) {
      var len = nodes[i].nodeValue.length;
      if (!startNode && from < acc + len) {
        startNode = nodes[i];
        startOffset = Math.max(0, from - acc);
      }
      if (to <= acc + len) {
        endNode = nodes[i];
        endOffset = Math.max(0, to - acc);
        break;
      }
      acc += len;
    }
    if (!startNode || !endNode)
      return null;
    var range = document.createRange();
    try {
      range.setStart(startNode, startOffset);
      range.setEnd(endNode, endOffset);
    } catch (error) {
      return null;
    }
    return range.cloneContents();
  }

  return {
    crossStepInTable: crossStepInTable,
    extendCrossSelectionHorizontal: extendCrossSelectionHorizontal,
    crossBounds: crossBounds,
    crossSelectionPlainText: crossSelectionPlainText,
    tableCellAbsSpan: tableCellAbsSpan,
    cellClipContents: cellClipContents
  };
  })();

  var CrossHtmlReplace = (function crossHtmlReplaceModule() {
  // 表格块在跨块选区里的 HTML：整表克隆后按区间裁行裁格，保留 <table> 结构。
  // 对齐行是编辑器内部的隐藏标记（原文里才有意义），HTML 里去掉。
  function crossTableHtml(el, from, to) {
    var source = el.querySelector('table');
    if (!source)
      return null;
    var clone = source.cloneNode(true);
    var rows = source.querySelectorAll('tr');
    var copies = clone.querySelectorAll('tr');
    for (var r = 0; r < rows.length; r++) {
      var row = rows[r];
      var copy = copies[r];
      if (!copy)
        continue;
      if (row.classList.contains('tbl-align')) {
        copy.parentNode.removeChild(copy);
        continue;
      }
      var cells = row.children;
      var cellCopies = copy.children;
      var kept = false;
      for (var c = 0; c < cells.length; c++) {
        var copyCell = cellCopies[c];
        if (!copyCell)
          continue;
        var span = TableCross.tableCellAbsSpan(el, cells[c]);
        if (!span)
          continue;
        var lo = Math.max(from, span.start);
        var hi = Math.min(to, span.end);
        if (hi <= lo) {
          copyCell.parentNode.removeChild(copyCell);
          continue;
        }
        kept = true;
        if (lo > span.start || hi < span.end) {
          var clipped = TableCross.cellClipContents(cells[c], lo - span.start, hi - span.start);
          while (copyCell.firstChild)
            copyCell.removeChild(copyCell.firstChild);
          if (clipped)
            copyCell.appendChild(clipped);
        }
      }
      if (!kept)
        copy.parentNode.removeChild(copy);
    }
    return clone;
  }

  // 跨块选区的 HTML：与纯文本同一区间口径，逐块裁剪，保留标题/列表/代码块
  // 的语义；表格按行列裁剪后仍是 <table>。已选区间之外的"未选中"内容不进来。
  function crossSelectionHtml() {
    var bounds = TableCross.crossBounds();
    if (!bounds || bounds.from === bounds.to)
      return '';
    var blocks = DocumentModel.collectBlocks();
    var gaps = DocumentModel.collectGaps();
    var list = BlockParse.blockList();
    var holder = document.createElement('div');
    var base = 0;
    for (var i = 0; i < blocks.length && base < bounds.to; i++) {
      var span = CrossRange.blockAbsoluteSpan(blocks, gaps, i);
      base = span.base;
      var lo = Math.max(bounds.from, span.base);
      var hi = Math.min(bounds.to, span.stop);
      if (hi <= lo || !list[i] || list[i].classList.contains('hr')) {
        base = span.stop;
        continue;
      }
      var el = list[i];
      if (el.classList.contains('table')) {
        var table = crossTableHtml(el, lo, hi);
        if (table)
          holder.appendChild(table);
        base = span.stop;
        continue;
      }
      var sub = CrossRange.crossBlockRange(el, lo - span.base, hi - span.base);
      if (!sub) {
        base = span.stop;
        continue;
      }
      var fragment = sub.cloneContents();
      var inner = CopySelection.blockSemantic(el);
      var only = fragment.childNodes.length === 1 ? fragment.firstChild : null;
      var shell;
      // 整块选中时片段已带出内层语义标签，不能再套一层（与 selectionHtml 同口径）
      if (inner && only && only.nodeType === 1 && only.nodeName === inner.nodeName) {
        shell = only;
      } else {
        shell = document.createElement(inner ? inner.tagName.toLowerCase() : 'p');
        shell.appendChild(fragment);
      }
      CopySelection.applyCopyStyle(inner || el, shell);
      CopySelection.inlineCodeTokenColors(el, sub, shell);
      holder.appendChild(shell);
      base = span.stop;
    }
    CopySelection.sanitizeCopyHtml(holder);
    return holder.innerHTML;
  }

  // 用 insert 替换跨块选区：整篇源码拼接后一次重建（一步撤销），光标落到替换末尾
  function replaceCrossSelection(insert) {
    var bounds = TableCross.crossBounds();
    if (!bounds)
      return false;
    var text = DocumentModel.currentSource();
    var from = Math.max(0, Math.min(bounds.from, text.length));
    var to = Math.max(0, Math.min(bounds.to, text.length));
    var next = text.slice(0, from) + insert + text.slice(to);
    crossSel = null;
    CrossRange.dropCrossLayer();
    CrossRange.announceCross();
    // 改动前的整篇状态先入栈：撤销要回到「选区还在」的那一步
    EditingSnapshot.commitHistory();
    var landed = Find.rebuildFromSourceText(next, from + insert.length);
    if (landed && landed.block) {
      landed.block.classList.add('editing');
      landed.block.focus();
      CaretEdit.placeBlockCaret(landed.block, landed.offset);
    }
    return true;
  }

  /* ---------------- 鼠标拖选跨块（原型） ----------------
     原生拖选同样出不了块：指针移出锚点块后交给自建选区。锚点在按下时按投点
     记住，之后每次移动只更新 focus；原生选区收成焦点处的折叠光标，高亮由
     覆盖层画。松手后选区保留，可直接删除/输入/复制，与 Shift+方向键同一套
     状态与清除时机。 */

  var DRAG_EDGE = 24;         // 距视口上下边缘多近开始自动滚动
  var DRAG_STEP = 18;
  return {
    crossSelectionHtml: crossSelectionHtml,
    replaceCrossSelection: replaceCrossSelection,
    DRAG_EDGE: DRAG_EDGE,
    DRAG_STEP: DRAG_STEP
  };
  })();
