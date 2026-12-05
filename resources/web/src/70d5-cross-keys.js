  var CrossKeys = (function crossKeysModule() {
  function handleSlashMenu(event) {
    if (!Menus.isSlashOpen())
      return false;
    if (event.key === 'ArrowDown' || event.key === 'ArrowUp') {
      event.preventDefault();
      Menus.moveSlash(event.key === 'ArrowDown' ? 1 : -1);
      return true;
    }
    if (event.key === 'Enter' || event.key === 'Tab') {
      event.preventDefault();
      Menus.insertSlashItem();
      return true;
    }
    if (event.key === 'Escape') {
      event.preventDefault();
      Menus.cancelSlash();
      return true;
    }
    return false;
  }

  function handleCrossEdit(event) {
    if (!crossSel)
      return false;
    if (event.key === 'Backspace' || event.key === 'Delete') {
      event.preventDefault();
      CrossHtmlReplace.replaceCrossSelection('');
      return true;
    }
    if (event.key === 'Enter') {
      event.preventDefault();
      CrossHtmlReplace.replaceCrossSelection('\n');
      return true;
    }
    if (event.key === 'Escape') {
      event.preventDefault();
      CrossRange.clearCrossSelection();
      return true;
    }
    return false;
  }

  function handleSelectionExtension(event, el, plainKeys) {
    if ((event.key === 'ArrowUp' || event.key === 'ArrowDown')
        && event.shiftKey && plainKeys
        && CrossPaint.extendCrossSelection(el, event.key === 'ArrowUp')) {
      event.preventDefault();
      return true;
    }
    if ((event.key === 'ArrowLeft' || event.key === 'ArrowRight')
        && event.shiftKey && plainKeys
        && TableCross.extendCrossSelectionHorizontal(el, event.key === 'ArrowLeft')) {
      event.preventDefault();
      return true;
    }
    return false;
  }

  function clearSelectionLeavingRange(event) {
    if (!crossSel)
      return;
    var leaving = event.key === 'ArrowLeft' || event.key === 'ArrowRight'
      || event.key === 'Home' || event.key === 'End'
      || event.key === 'PageUp' || event.key === 'PageDown'
      || event.key === 'Tab'
      || ((event.key === 'ArrowUp' || event.key === 'ArrowDown') && !event.shiftKey);
    if (leaving)
      CrossRange.clearCrossSelection();
  }

  function handleVerticalNavigation(event, el) {
    if (event.key !== 'ArrowUp' && event.key !== 'ArrowDown')
      return false;
    if (event.shiftKey || event.metaKey || event.ctrlKey || event.altKey)
      return false;
    var selection = window.getSelection();
    if (!selection || !selection.rangeCount || !selection.getRangeAt(0).collapsed
        || !el.contains(selection.getRangeAt(0).startContainer))
      return false;
    if (!Navigation.moveCaretAcrossBlock(el, event.key === 'ArrowUp'))
      return false;
    event.preventDefault();
    return true;
  }

  function handleNativeCrossDelete(event) {
    if ((event.key !== 'Backspace' && event.key !== 'Delete')
        || event.metaKey || event.ctrlKey)
      return false;
    if (!JoinIndent.deleteNativeCrossSelection())
      return false;
    event.preventDefault();
    return true;
  }

  function handleTableKeys(event, el, inTable) {
    if (!inTable)
      return false;
    if (event.key === 'Tab') {
      event.preventDefault();
      RenderBlocks.moveTableCell(el, event.shiftKey ? -1 : 1);
      return true;
    }
    if (event.key === 'Enter') {
      // Cmd/Ctrl+Enter 在当前行下方加一行、加 Shift 在上方加一行（光标落新行
      // 同列首格）；裸回车既不新增行也不插入换行，避免一次误触改掉表格结构。
      event.preventDefault();
      if ((event.metaKey || event.ctrlKey) && !event.altKey)
        RenderBlocks.insertTableRow(el, !event.shiftKey);
      return true;
    }
    if (event.key === 'Backspace' || event.key === 'Delete') {
      var selection = window.getSelection();
      if (selection.rangeCount && !selection.getRangeAt(0).collapsed
          && CellEdit.rangeCrossesCells(el, selection.getRangeAt(0))) {
        event.preventDefault();
        CellEdit.clearSelectedCellText(el, selection.getRangeAt(0));
        return true;
      }
      if (CellEdit.atCellEdge(el, event.key === 'Backspace', event))
        return true;
    }
    return false;
  }

  function stripStructuralPrefix(el) {
    var raw = BlockParse.rawOf(el);
    EditingSnapshot.commitHistory();
    BlockParse.applyRawToBlock(el,
      BlockParse.contentOfRaw(raw, BlockParse.kindOfRaw(raw)), 0, 0, true);
    setTimeout(EditingSnapshot.commitHistory, 0);
  }

  function mergeOrStripAtBlockStart(el, blocking) {
    var previous = el.previousElementSibling;
    if (previous && previous.classList.contains('block')
        && JoinIndent.blockType(previous) === JoinIndent.blockType(el)) {
      JoinIndent.mergeBack(el);
      return;
    }
    if (blocking) {
      stripStructuralPrefix(el);
      return;
    }
    var kind = JoinIndent.blockType(el);
    if (kind === 'ul' || kind === 'ol' || kind === 'quote'
        || kind === 'code' || kind.charAt(0) === 'h')
      stripStructuralPrefix(el);
  }

  function handleMarkerDelete(event, el) {
    if (!Config.INLINE_PROTO
        || (event.key !== 'Backspace' && event.key !== 'Delete'))
      return false;
    var backward = event.key === 'Backspace';
    var neighbour = MarkerCaret.markerAdjacent(el, backward ? -1 : 1);
    if (neighbour) {
      event.preventDefault();
      // 块内行首退格：换行标记右侧退格 = 并入上一行，不能只是跨过标记
      if (backward && neighbour.classList.contains('mk-nl')) {
        JoinIndent.joinPrevLine(el);
        return true;
      }
      // 标记不可见：直接删掉它另一侧同一行内的可见字符，而不是把光标停在
      // 标记边上（那样看起来像没反应）。跨行/跨列表项时退回“跨过标记”。
      var caret = window.getSelection().getRangeAt(0);
      var prefix = neighbour.classList.contains('mk-head')
        || neighbour.classList.contains('mk-bullet')
        || neighbour.classList.contains('mk-quote');
      if (!prefix && MarkerCaret.deleteVisibleChar(el, caret, backward, neighbour))
        return true;
      MarkerCaret.collapseAt(neighbour, backward);
      return true;
    }
    // 标记在光标前方挡住原生删除时，自己删掉光标另一侧的可见字符。
    // 删不动也必须 preventDefault：原生删除会紧贴着 contenteditable=false
    // 的原子对象执行，可能把它或相邻结构一起带走。
    var blocking = MarkerCaret.markerAdjacent(el, backward ? 1 : -1);
    if (!blocking)
      return false;
    event.preventDefault();
    var range = window.getSelection().getRangeAt(0);
    var structural = blocking.classList.contains('mk-head')
      || blocking.classList.contains('mk-bullet')
      || blocking.classList.contains('mk-quote');
    if (backward && structural && CaretOffset.caretOffset(el) === 0) {
      mergeOrStripAtBlockStart(el, blocking);
      return true;
    }
    MarkerCaret.deleteVisibleChar(el, range, backward, blocking);
    return true;
  }

  function handleMarkerArrows(event, el) {
    if (!Config.INLINE_PROTO
        || (event.key !== 'ArrowLeft' && event.key !== 'ArrowRight'))
      return false;
    var inside = MarkerCaret.caretInsideMarker();
    if (inside) {
      event.preventDefault();
      MarkerCaret.collapseAt(inside, event.key === 'ArrowLeft');
      return true;
    }
    // 块首（或行首）紧贴不可编辑原子对象时，WebKit 的方向键会原地不动，
    // 光标看起来“卡”在折叠标记边上。这里显式跨过紧贴光标的标记。
    var adjacent = MarkerCaret.markerAdjacent(el, event.key === 'ArrowLeft' ? -1 : 1);
    if (!adjacent)
      return false;
    event.preventDefault();
    MarkerCaret.collapseAt(adjacent, event.key === 'ArrowLeft');
    return true;
  }

  function handleEnter(event, el) {
    if (event.key !== 'Enter')
      return false;
    if (LayoutCode.isCodeBlock(el)) {
      // 代码块里的回车只加一行，不切块；Shift+Enter 同样按换行处理
      event.preventDefault();
      if (CaretCode.insertCodeText(el, '\n')) {
        DocumentModel.scheduleDirty();
        EditingSnapshot.scheduleCommit();
      }
      return true;
    }
    if (el.classList.contains('hr')) {
      // 分割线没有可拆的文本：直接 splitBlock 会把 --- 变成两个空段，
      // 分割线凭空消失。回车应在其后插入一个空正文块，分割线留在原地。
      event.preventDefault();
      EditingSnapshot.commitHistory();
      BlockConvert.insertBlockAfter(el, '', 0);
      EditingSnapshot.commitHistory();
      DocumentModel.scheduleDirty();
      return true;
    }
    if (event.shiftKey)
      return false;
    event.preventDefault();
    SplitBlock.splitBlock(el);
    return true;
  }

  function handleBlockStartBackspace(event, el, inTable) {
    // 表格单元格外没有“块首”概念：光标停在首格行首时不能把整张表并入上一段。
    if (event.key !== 'Backspace' || event.metaKey || event.ctrlKey || inTable
        || CaretOffset.caretOffset(el) !== 0)
      return false;
    var previous = el.previousElementSibling;
    if (previous && previous.classList.contains('block')) {
      event.preventDefault();
      JoinIndent.mergeBack(el);
      return true;
    }
    if (previous)
      return false;
    var kind = JoinIndent.blockType(el);
    if (kind !== 'ul' && kind !== 'ol' && kind !== 'quote'
        && kind !== 'code' && kind.charAt(0) !== 'h')
      return false;
    event.preventDefault();
    stripStructuralPrefix(el);
    return true;
  }

  function handleTab(event, el) {
    if (event.key !== 'Tab')
      return false;
    event.preventDefault();
    if (event.shiftKey)
      JoinIndent.outdentCurrentLine(el);
    else
      JoinIndent.indentCurrentLine(el);
    return true;
  }

  function handle(event) {
    var el = CaretCode.blockOf(event.target);
    if (!el || Composition.isComposing())
      return;
    var plainKeys = !event.metaKey && !event.ctrlKey && !event.altKey;
    if (handleSlashMenu(event) || handleCrossEdit(event)
        || handleSelectionExtension(event, el, plainKeys))
      return;
    clearSelectionLeavingRange(event);
    if (handleVerticalNavigation(event, el) || handleNativeCrossDelete(event))
      return;
    var inTable = el.classList.contains('table');
    if (handleTableKeys(event, el, inTable) || handleMarkerDelete(event, el)
        || handleMarkerArrows(event, el) || handleEnter(event, el)
        || handleBlockStartBackspace(event, el, inTable))
      return;
    handleTab(event, el);
  }

  return { handle: handle };
  })();

  Core.root.addEventListener('keydown', function (event) {
    CrossKeys.handle(event);
  }, true);

  function isActive() {
    return !!crossSel;
  }

  return {
    clearCrossSelection: CrossRange.clearCrossSelection,
    absoluteOf: CrossRange.absoluteOf,
    paintCrossSelection: CrossPaint.paintCrossSelection,
    crossSelectionPlainText: TableCross.crossSelectionPlainText,
    crossSelectionHtml: CrossHtmlReplace.crossSelectionHtml,
    replaceCrossSelection: CrossHtmlReplace.replaceCrossSelection,
    crossBounds: TableCross.crossBounds,
    isActive: isActive
  };
  })();
