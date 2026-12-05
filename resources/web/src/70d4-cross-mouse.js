  (function dragSelectModule() {
  // 在冒泡阶段记录锚点：块内的特殊按下（徽标、行号栏、表格格线）已经
  // preventDefault，不能再起拖选
  document.addEventListener('mousedown', function (event) {
    dragCross = null;
    if (event.defaultPrevented || event.button !== 0 || event.shiftKey
        || ViewState.mode() !== 'wysiwyg')
      return;
    var el = CaretCode.blockOf(event.target);
    if (!el)
      return;
    var hit = DragScroll.crossHitAt(event.clientX, event.clientY);
    if (!hit || hit.el !== el)
      return;
    dragCross = {
      anchor: hit.abs,
      el: el,
      x: event.clientX,
      y: event.clientY,
      goalX: event.clientX
    };
  });

  document.addEventListener('mousemove', function (event) {
    if (!dragCross || event.buttons !== 1)
      return;
    DragScroll.updateCrossDrag(event.clientX, event.clientY);
  });

  document.addEventListener('mouseup', function () {
    if (!dragCross)
      return;
    dragCross = null;
    DragScroll.stopDragScroll();
  });
  })();
