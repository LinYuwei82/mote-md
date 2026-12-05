  (function inputEventsModule() {
  /* ---------------- DOM 事件 ---------------- */

  function handleLanguageBadge(event, el) {
    var badge = LayoutCode.isCodeBlock(el) && event.target.closest
      ? event.target.closest('.code-lang') : null;
    if (!badge)
      return false;
    // 捕获阶段 preventDefault 后原生不会把焦点/光标挪进徽标；下拉挂在 body 上，
    // 不受代码块 overflow 影响。
    event.preventDefault();
    CaretEdit.clearPendingOffset();
    Menus.openLangMenu(el, badge);
    return true;
  }

  function handleGutterClick(event, el) {
    var gutter = LayoutCode.isCodeBlock(el) && event.target.closest
      ? event.target.closest('.gutter') : null;
    if (!gutter)
      return false;
    // 行号栏不可编辑：光标放到同一行代码行首，绝不能落进栏里，否则输入会
    // 写进行号栏或 <pre> 外层，破坏结构。
    event.preventDefault();
    var code = LayoutCode.codeEl(el);
    if (!code)
      return true;
    var offset = LayoutCode.codeLineStart(code,
      LayoutCode.gutterLineAt(gutter, event.clientY));
    if (el.classList.contains('editing'))
      CaretOffset.setSelectionRange(code, offset);
    else {
      CaretEdit.setPendingOffset(offset);
      el.focus();
    }
    return true;
  }

  function handleTableBlankClick(event, el) {
    if (!Config.INLINE_PROTO || !el.classList.contains('table'))
      return false;
    var tableHit = document.caretRangeFromPoint(event.clientX, event.clientY);
    var hitNode = tableHit ? tableHit.startContainer : null;
    var hitParent = hitNode ? (hitNode.nodeType === 1 ? hitNode : hitNode.parentNode) : null;
    var cell = hitParent && hitParent.closest ? hitParent.closest('th,td') : null;
    if (cell && cell.closest('.tbl-align'))
      cell = null;
    if (cell)
      return false;
    var nearest = CaretEdit.cellFromPoint(el, event.clientX, event.clientY);
    if (!nearest)
      return true;
    event.preventDefault();
    if (!el.classList.contains('editing')) {
      CaretEdit.clearPendingOffset();
      el.focus();
    }
    CaretEdit.caretInCellEnd(nearest);
    return true;
  }

  function handleHorizontalRuleClick(event, el) {
    if (!Config.INLINE_PROTO || !el.classList.contains('hr')
        || !el.classList.contains('editing'))
      return false;
    var source = el.querySelector('.hr-src');
    var hit = document.caretRangeFromPoint(event.clientX, event.clientY);
    var inSource = source && hit
      && (source === hit.startContainer || source.contains(hit.startContainer));
    if (!source || inSource)
      return false;
    // 点到横线本身而不是叠在上面的原文时，光标放回原文行尾。
    event.preventDefault();
    CellEdit.caretAtEdge(source, false);
    return true;
  }

  function keepEditingCaretInCode(event, el) {
    if (!el.classList.contains('editing'))
      return false;
    // 点在代码块空白处可能让光标落到 <pre>/块外；收回 <code> 末尾。
    if (LayoutCode.isCodeBlock(el) && document.caretRangeFromPoint) {
      var inner = LayoutCode.codeEl(el);
      var hit = document.caretRangeFromPoint(event.clientX, event.clientY);
      if (inner && hit && hit.startContainer !== inner
          && !inner.contains(hit.startContainer)) {
        event.preventDefault();
        CaretOffset.setSelectionRange(inner, inner.textContent.length);
      }
    }
    CaretEdit.clearPendingOffset();
    return true;
  }

  function rememberPendingCaret(event, el) {
    var range = document.caretRangeFromPoint(event.clientX, event.clientY);
    var scope = LayoutCode.isCodeBlock(el) ? LayoutCode.codeEl(el) : el;
    if (!range || !scope) {
      CaretEdit.clearPendingOffset();
      return;
    }
    var prefix = document.createRange();
    prefix.selectNodeContents(scope);
    try {
      prefix.setEnd(range.startContainer, range.startOffset);
    } catch (error) {
      CaretEdit.clearPendingOffset();
      return;
    }
    CaretEdit.setPendingOffset(prefix.toString().length);
  }

  // 点击渲染态时记录光标大致位置，切到源码态后尽量落在同一处。
  document.addEventListener('mousedown', function (event) {
    // 任何一次按下都结束自建跨块选区：原生选区接管，覆盖层不能残留。
    Cross.clearCrossSelection();
    var el = CaretCode.blockOf(event.target);
    if (!el || !document.caretRangeFromPoint) {
      CaretEdit.clearPendingOffset();
      return;
    }
    if (handleLanguageBadge(event, el) || handleGutterClick(event, el)
        || handleTableBlankClick(event, el) || handleHorizontalRuleClick(event, el)
        || keepEditingCaretInCode(event, el))
      return;
    rememberPendingCaret(event, el);
  }, true);

  Core.root.addEventListener('focusin', function (event) {
    if (Composition.isComposing() || EditingSnapshot.isSuppressed())
      return;
    var el = CaretCode.blockOf(event.target);
    if (!el)
      return;
    CaretEdit.enterEdit(el);
  });

  Core.root.addEventListener('focusout', function (event) {
    if (EditingSnapshot.isSuppressed())
      return;
    var el = CaretCode.blockOf(event.target);
    if (!el)
      return;
    if (event.relatedTarget && el.contains(event.relatedTarget))
      return;
    CaretEdit.leaveEdit(el);
  });

  // 任务复选框：按下时阻止聚焦与选区折叠，点击只切换该行的勾选标记。
  Core.root.addEventListener('mousedown', function (event) {
    var box = event.target;
    // 复制按钮不抢焦点：preventDefault 后选区/光标都留在原处，既不会把代码块
    // 切进编辑态，也不会触发 focusin 里的编辑流程。
    if (box && box.closest && box.closest('.code-copy')) {
      event.preventDefault();
      return;
    }
    if (box && box.classList && box.classList.contains('task-check'))
      event.preventDefault();
  });

  Core.root.addEventListener('click', function (event) {
    var target = event.target;
    var copyBtn = target && target.closest ? target.closest('.code-copy') : null;
    if (copyBtn) {
      event.preventDefault();
      LayoutCode.copyCodeBlock(copyBtn);
      return;
    }
    var anchor = target && target.closest ? target.closest('a.md-link') : null;
    if (anchor) {
      // 链接永远不让 WebView 自己导航：普通点击只落到「进入编辑」，
      // Cmd/Ctrl+Click 交给外壳决定（浏览器 / 应用内打开 .md）。
      event.preventDefault();
      var href = anchor.getAttribute('data-href') || anchor.getAttribute('href') || '';
      // 文档内锚点自己跳，不交给外壳：外壳没有标题锚点，只会提示「暂不支持」
      if (href.charAt(0) === '#') {
        if (!Toc.scrollToAnchor(href))
          Util.post({ type: 'status', message: '锚点链接 ' + href + ' 未找到对应标题' });
        return;
      }
      if (event.metaKey || event.ctrlKey) {
        Util.post({ type: 'openLink', href: href });
      }
      return;
    }
    var box = target;
    if (!box || !box.classList || !box.classList.contains('task-check'))
      return;
    event.preventDefault();
    RenderBlocks.toggleTaskCheckbox(box);
  });

  Core.root.addEventListener('input', function (event) {
    if (EditingSnapshot.isSuppressed())
      return;
    var el = CaretCode.blockOf(event.target);
    if (!el)
      return;
    if (Find.isOpen())
      Find.scheduleFind();
    if (LayoutCode.isCodeBlock(el)) {
      // 徽标被原生删除（整块选中后删除）：语义等于清空语言，补回空徽标，
      // 用户可再点开选择器重选；徽标不可编辑，光标放回正文首行。
      if (!el.querySelector('.code-lang')) {
        el.dataset.lang = '';
        el.dataset.raw = LayoutCode.codeRaw(el);
        var revived = CaretCode.ensureLangBadge(el);
        var codeStart = LayoutCode.codeEl(el);
        if (revived && codeStart)
          CaretOffset.setSelectionRange(codeStart, 0);
        DocumentModel.scheduleDirty();
        EditingSnapshot.scheduleCommit();
        return;
      }
      if (Composition.isComposing()) {
        // 组合输入期间不重建 DOM（会打断输入法），只同步原文；结构等
        // compositionend 再一次性整理，光标位置交给输入法自己维护。
        el.dataset.raw = LayoutCode.codeRaw(el, LayoutCode.codeText(el));
        el._codeStale = true;
        return;
      }
      // 只重建 <code> 的行内 span，文本、字体、行高、宽度都不变；随后恢复光标
      CaretCode.syncCode(el, true);
      DocumentModel.scheduleDirty();
      EditingSnapshot.scheduleCommit();
      return;
    }
    if (Composition.isComposing())
      return;
    el.dataset.raw = el.textContent;
    MenuOverlay.updatePlaceholder();
    Menus.handleSlashInput(el);
    DocumentModel.scheduleDirty();
    EditingSnapshot.scheduleCommit();
    Toc.scheduleTocRefresh();
  });
  })();
