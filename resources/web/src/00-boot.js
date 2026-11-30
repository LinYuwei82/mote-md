(function () {
  'use strict';
  // [perf] 仅测量用：记录页面脚本开始时的 monotonic/墙钟时钟，供与原生打点对齐。
  window.__motePerfBoot = window.MOTE_PERF
    ? { epoch: Date.now(), now: performance.now() }
    : null;

