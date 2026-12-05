  var FindMatch = (function findMatchModule() {
  /* ---- 替换：命中 → 整篇原文的绝对区间 ---- */

  // 命中边界落在行内格式内部时，整段替换会把外侧的开标记留下、把闭标记删掉，
  // 产生不成对的 ** / ` / [ 等。代码块不适用这条：高亮会把一行拆成多个 span，
  // 但 raw 仍是连续的，跨 span 替换是安全的。
  var FIND_INLINE_HOSTS = {
    STRONG: 1, EM: 1, DEL: 1, S: 1, A: 1, CODE: 1,
    MARK: 1, SUP: 1, SUB: 1, KBD: 1, SPAN: 1
  };

  function findBoundarySafe(block, node) {
    if (LayoutCode.isCodeBlock(block))
      return true;
    var current = node && node.nodeType === 3 ? node.parentNode : node;
    while (current && current !== block) {
      if (current.nodeType === 1 && FIND_INLINE_HOSTS[current.nodeName])
        return false;
      current = current.parentNode;
    }
    return true;
  }

  // 块内命中允许跨文本节点，但两个端点都必须在行内格式之外；这样区间里要么
  // 没有标记，要么是完整的行内结构，替换后 Markdown 仍然合法。返回绝对区间。
  function findMatchSpan(match) {
    if (findInSource)
      return { start: match.start, end: match.end, sameBlock: true, source: true };
    var range = match.range;
    if (!range || !range.startContainer.isConnected || !range.endContainer.isConnected)
      return null;
    var startBlock = CaretCode.blockOf(range.startContainer) || match.block;
    var endBlock = CaretCode.blockOf(range.endContainer) || match.endBlock || startBlock;
    if (!startBlock || !endBlock || !startBlock.isConnected || !endBlock.isConnected)
      return null;
    if (!findBoundarySafe(startBlock, range.startContainer)
        || !findBoundarySafe(endBlock, range.endContainer))
      return null;
    var sameBlock = startBlock === endBlock;
    var startScope = LayoutCode.isCodeBlock(startBlock) ? LayoutCode.codeEl(startBlock) : startBlock;
    var endScope = LayoutCode.isCodeBlock(endBlock) ? LayoutCode.codeEl(endBlock) : endBlock;
    if (!startScope || !endScope)
      return null;
    var start = CaretCode.offsetIn(startScope, range.startContainer, range.startOffset);
    var end = CaretCode.offsetIn(endScope, range.endContainer, range.endOffset);
    if (start < 0 || end < 0)
      return null;
    if (LayoutCode.isCodeBlock(startBlock))
      start += LayoutCode.codePrefixLength(startBlock);
    if (LayoutCode.isCodeBlock(endBlock))
      end += LayoutCode.codePrefixLength(endBlock);
    var list = BlockParse.blockList();
    var si = list.indexOf(startBlock);
    var ei = list.indexOf(endBlock);
    if (si < 0 || ei < 0 || ei < si)
      return null;
    var blocks = DocumentModel.collectBlocks();
    var gaps = DocumentModel.collectGaps();
    var startAbs = DocumentModel.blockStartOffset(blocks, gaps, si) + start;
    var endAbs = DocumentModel.blockStartOffset(blocks, gaps, ei) + end;
    if (endAbs < startAbs)
      return null;
    return {
      start: startAbs,
      end: endAbs,
      sameBlock: sameBlock,
      startBlock: startBlock,
      endBlock: endBlock,
      startIndex: si,
      endIndex: ei,
      startRelative: start,
      endRelative: end
    };
  }

  function replacementProblem(match, repl) {
    if (repl.indexOf('\0') >= 0)
      return '替换文本含非法字符';
    if (findInSource)
      return repl.indexOf('\n') >= 0 ? '替换文本不能含换行' : '';
    var span = findMatchSpan(match);
    if (!span)
      return '命中边界在行内格式内部或已失效，未替换';
    if (!span.sameBlock) {
      if (LayoutCode.isCodeBlock(span.startBlock) || LayoutCode.isCodeBlock(span.endBlock)
          || span.startBlock.classList.contains('table')
          || span.endBlock.classList.contains('table')
          || span.startBlock.classList.contains('hr')
          || span.endBlock.classList.contains('hr'))
        return '跨块替换不支持代码块/表格/分隔线边界';
      var list = BlockParse.blockList();
      for (var i = span.startIndex + 1; i < span.endIndex; i++) {
        var between = list[i];
        if (LayoutCode.isCodeBlock(between) || between.classList.contains('table')
            || between.classList.contains('hr'))
          return '跨块区间包含代码块/表格/分隔线，未替换';
      }
      return '';
    }
    if (repl.indexOf('\n') >= 0)
      return '替换文本不能含换行';
    var block = span.startBlock;
    if (block.classList.contains('hr'))
      return '分隔线不支持替换';
    if (block.classList.contains('table') && repl.indexOf('|') >= 0)
      return '替换文本含 |，会改变表格列结构，已跳过';
    if (LayoutCode.isCodeBlock(block) && repl.indexOf('```') >= 0)
      return '替换文本含 ```，会破坏代码围栏，已跳过';
    return '';
  }

  function rerenderFromRaw(block, raw, wasEditing) {
    RenderBlocks.renderBlock(block, raw);
    if (wasEditing && !block.classList.contains('editing'))
      block.classList.add('editing');
    if (LayoutCode.isCodeBlock(block))
      LayoutCode.normalizeCodeScrolls(block);
  }

  // 跨块替换后整篇重建：一次撤销步、保持滚动位置，返回替换末尾所在的块与块内偏移。
  function rebuildFromSourceText(text, caret) {
    var scrollY = window.scrollY;
    var layout = LayoutCode.splitSourceLayout(text);
    EditingSnapshot.setSuppressed(true);
    EditingSnapshot.mountBlocks(layout.blocks, layout.gaps, layout.trail);
    EditingSnapshot.setSuppressed(false);
    var at = EditingSnapshot.locateBlock(layout.blocks, layout.gaps, caret);
    EditingSnapshot.commitHistory();
    Toc.scheduleTocRefresh();
    window.scrollTo(window.scrollX, scrollY);
    return { block: Core.root.children[at.index] || null, offset: at.start };
  }

  return {
    findMatchSpan: findMatchSpan,
    replacementProblem: replacementProblem,
    rerenderFromRaw: rerenderFromRaw,
    rebuildFromSourceText: rebuildFromSourceText
  };
  })();

  var ReplaceRun = (function replaceRunModule() {
  function replaceCurrent() {
    if (!findMatches.length) {
      FindPaint.setFindNote('没有可替换的命中');
      return;
    }
    var match = findMatches[findActive];
    var repl = findReplace ? findReplace.value : '';
    var problem = FindMatch.replacementProblem(match, repl);
    if (problem) {
      FindPaint.setFindNote(problem);
      return;
    }
    var keep = findActive;
    if (findInSource) {
      var value = Core.sourceEl.value;
      Core.sourceEl.value = value.slice(0, match.start) + repl + value.slice(match.end);
      EditingSnapshot.commitHistory();
      Toc.scheduleTocRefresh();
      FindScan.findScan(findInput.value);
      if (findMatches.length) {
        findActive = Math.min(keep, findMatches.length - 1);
        FindPaint.updateFindCount();
      }
      FindPaint.setFindNote('已替换 1 处');
      return;
    }
    var span = FindMatch.findMatchSpan(match);
    if (!span) {
      FindPaint.setFindNote('命中已失效，请重新查找');
      return;
    }
    if (!span.sameBlock) {
      var text = DocumentModel.currentSource();
      if (span.end > text.length) {
        FindPaint.setFindNote('命中已失效，请重新查找');
        return;
      }
      var landed = FindMatch.rebuildFromSourceText(
        text.slice(0, span.start) + repl + text.slice(span.end),
        span.start + repl.length);
      findCaret = landed.block ? { block: landed.block, offset: landed.offset } : null;
      findJumped = null;
      FindScan.findScan(findInput.value);
      if (findMatches.length) {
        findActive = Math.min(keep, findMatches.length - 1);
        FindPaint.paintFind();
        FindPaint.updateFindCount();
      }
      if (findInput)
        findInput.focus();
      FindPaint.setFindNote('已替换 1 处（跨块）');
      return;
    }
    var block = span.startBlock;
    var raw = block.dataset.raw || '';
    var wasEditing = block.classList.contains('editing');
    FindMatch.rerenderFromRaw(block,
      raw.slice(0, span.startRelative) + repl + raw.slice(span.endRelative), wasEditing);
    EditingSnapshot.commitHistory();
    Toc.scheduleTocRefresh();
    FindScan.findScan(findInput.value);
    if (findMatches.length) {
      findActive = Math.min(keep, findMatches.length - 1);
      FindPaint.paintFind();
      FindPaint.updateFindCount();
    }
    FindPaint.setFindNote('已替换 1 处');
  }

  // 只要有一个跨块命中就统一按绝对区间从后往前改整篇源码，最后重建一次。
  function replaceAllAcrossBlocks(repl, query) {
    var text = DocumentModel.currentSource();
    var spans = [];
    var skipped = 0;
    for (var m = 0; m < findMatches.length; m++) {
      if (FindMatch.replacementProblem(findMatches[m], repl)) {
        skipped++;
        continue;
      }
      var span = FindMatch.findMatchSpan(findMatches[m]);
      if (!span || span.end > text.length) {
        skipped++;
        continue;
      }
      spans.push(span);
    }
    if (!spans.length) {
      FindPaint.setFindNote('没有可替换的命中');
      return;
    }
    spans.sort(function (a, b) { return b.start - a.start; });
    // 从后往前改：最后一个替换的末尾在后续修改中不会再移动
    var caret = spans[0].start + repl.length;
    for (var i = 0; i < spans.length; i++)
      text = text.slice(0, spans[i].start) + repl + text.slice(spans[i].end);
    var landed = FindMatch.rebuildFromSourceText(text, caret);
    findCaret = landed.block ? { block: landed.block, offset: landed.offset } : null;
    findJumped = null;
    FindScan.findScan(query);
    FindPaint.paintFind();
    FindPaint.updateFindCount();
    if (findInput)
      findInput.focus();
    FindPaint.setFindNote(skipped
      ? '已替换 ' + spans.length + ' 处，跳过 ' + skipped + ' 处（跨行内标记/结构限制）'
      : '全部替换 ' + spans.length + ' 处');
  }

  function replaceAllInSource(repl, query) {
    var done = findMatches.length;
    var value = Core.sourceEl.value;
    for (var i = done - 1; i >= 0; i--)
      value = value.slice(0, findMatches[i].start) + repl + value.slice(findMatches[i].end);
    Core.sourceEl.value = value;
    EditingSnapshot.commitHistory();
    Toc.scheduleTocRefresh();
    FindScan.findScan(query);
    FindPaint.updateFindCount();
    FindPaint.setFindNote('全部替换 ' + done + ' 处');
  }

  function hasCrossBlockMatch() {
    for (var i = 0; i < findMatches.length; i++) {
      var span = FindMatch.findMatchSpan(findMatches[i]);
      if (span && !span.sameBlock)
        return true;
    }
    return false;
  }

  function groupReplacementsByBlock(repl) {
    var groups = [];
    var skipped = 0;
    for (var i = 0; i < findMatches.length; i++) {
      if (FindMatch.replacementProblem(findMatches[i], repl)) {
        skipped++;
        continue;
      }
      var span = FindMatch.findMatchSpan(findMatches[i]);
      if (!span) {
        skipped++;
        continue;
      }
      var slot = -1;
      for (var g = 0; g < groups.length; g++) {
        if (groups[g].block === span.startBlock) {
          slot = g;
          break;
        }
      }
      if (slot < 0) {
        groups.push({ block: span.startBlock, spans: [] });
        slot = groups.length - 1;
      }
      groups[slot].spans.push({ start: span.startRelative, end: span.endRelative });
    }
    return { groups: groups, skipped: skipped };
  }

  function applyBlockReplacements(groups, repl) {
    var done = 0;
    for (var g = 0; g < groups.length; g++) {
      var target = groups[g].block;
      var text = target.dataset.raw || '';
      var spans = groups[g].spans.sort(function (a, b) { return b.start - a.start; });
      for (var s = 0; s < spans.length; s++)
        text = text.slice(0, spans[s].start) + repl + text.slice(spans[s].end);
      FindMatch.rerenderFromRaw(target, text, target.classList.contains('editing'));
      done += spans.length;
    }
    return done;
  }

  function finishReplaceAll(query, done, skipped) {
    if (done) {
      EditingSnapshot.commitHistory();
      Toc.scheduleTocRefresh();
      FindScan.findScan(query);
      FindPaint.paintFind();
      FindPaint.updateFindCount();
    }
    FindPaint.setFindNote(skipped
      ? '已替换 ' + done + ' 处，跳过 ' + skipped + ' 处（跨行内标记/结构限制）'
      : '全部替换 ' + done + ' 处');
  }

  function replaceAll() {
    if (!findMatches.length) {
      FindPaint.setFindNote('没有可替换的命中');
      return;
    }
    var repl = findReplace ? findReplace.value : '';
    var query = findInput.value;
    if (findInSource) {
      replaceAllInSource(repl, query);
      return;
    }
    // 只要命中里有跨块的，就整篇改一次；否则按块重排（更快，也保留编辑态）。
    if (hasCrossBlockMatch()) {
      replaceAllAcrossBlocks(repl, query);
      return;
    }
    var grouped = groupReplacementsByBlock(repl);
    var done = applyBlockReplacements(grouped.groups, repl);
    finishReplaceAll(query, done, grouped.skipped);
  }

  return {
    replaceCurrent: replaceCurrent,
    replaceAll: replaceAll
  };
  })();
