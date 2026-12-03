// Mote 开发态 IPC 适配层（仅 Vite dev server 注入，生产页面不加载）。
//
// 三件事：
// 1. Windows 原生壳：把前端使用的 webkit.messageHandlers.mote 映射到 WebView2，
//    并在消息上带 #gN 页面代次（与 shell/fenestra_win/mote_fenestra_win_page.cpp
//    的 kBridgeScript 保持一致；改这里时同步核对那边）。
// 2. macOS 原生壳：WKWebView 自带 messageHandlers.mote，无需在页面侧适配。
// 3. 纯浏览器（不带 shell 参数）：装一个最小 mock host，让编辑器能独立渲染和编辑。
//
// 另外把 core 写进来的 file:// <base> 换成 /__mote/fs/，这样 dev server 能代理
// 文档目录里的相对图片；生产页面仍用 file:// base，不受影响。
(function () {
  'use strict';

  var params = new URLSearchParams(location.search || '');
  var shell = params.get('shell') || '';
  var hasNative = !!(window.webkit && window.webkit.messageHandlers
    && window.webkit.messageHandlers.mote);

  function generation() {
    var m = /^#g(\d+)/.exec(location.hash || '');
    return m ? m[1] : '0';
  }

  // ---- Windows 原生壳：webkit.messageHandlers.mote -> WebView2 ----
  function installWindowsBridge() {
    if (shell !== 'win' || hasNative)
      return;
    window.webkit = window.webkit || {};
    window.webkit.messageHandlers = window.webkit.messageHandlers || {};
    window.webkit.messageHandlers.mote = {
      postMessage: function (message) {
        var payload = (typeof message === 'string') ? message : JSON.stringify(message);
        try {
          window.chrome.webview.postMessage('mote:' + generation() + ':' + payload);
        } catch (e) {}
      }
    };
    if (window.chrome && window.chrome.webview) {
      window.chrome.webview.addEventListener('message', function (event) {
        var data = event.data;
        if (typeof data === 'string') {
          try { data = JSON.parse(data); } catch (e) { return; }
        }
        if (data && data.__mote === 'setMarkdown' && window.mote)
          window.mote.setMarkdown(data.text);
      });
    }
  }

  // ---- 纯浏览器：最小 mock host，只在没有原生壳时启用 ----
  function installMockHost() {
    if (shell || hasNative)
      return;
    var handlers = {
      ready: function () {
        fetch('/__mote/sample')
          .then(function (response) { return response.ok ? response.text() : ''; })
          .then(function (text) {
            window.mote.setMarkdown(text || '# Mote dev\n\n在浏览器里跑的前端。');
          })
          .catch(function () {
            window.mote.setMarkdown('# Mote dev\n\n在浏览器里跑的前端。');
          });
      },
      save: function (message) {
        console.info('[mote dev] save', (message.text || '').length, 'chars');
      },
      open: function () { console.info('[mote dev] open dialog'); },
      openLink: function (message) {
        console.info('[mote dev] openLink', message.href);
        try { window.open(message.href, '_blank', 'noopener'); } catch (e) {}
      },
      clipboardWrite: function (message) {
        if (navigator.clipboard && message.text)
          navigator.clipboard.writeText(message.text).catch(function () {});
      },
      status: function (message) { console.info('[mote dev] status', message.message); },
      error: function (message) { console.error('[mote dev] error', message.message); },
      log: function (message) { console.info('[mote dev]', message.message); }
    };
    window.webkit = window.webkit || {};
    window.webkit.messageHandlers = window.webkit.messageHandlers || {};
    window.webkit.messageHandlers.mote = {
      postMessage: function (message) {
        var data = message;
        if (typeof data === 'string') {
          try { data = JSON.parse(data); } catch (e) { return; }
        }
        if (!data || !data.type)
          return;
        var handler = handlers[data.type];
        if (handler)
          handler(data);
      }
    };
  }

  // ---- <base>：file:// 目录 -> dev server 的只读文件代理 ----
  function devBaseHref(href) {
    var url;
    try { url = new URL(href, location.href); } catch (e) { return ''; }
    if (url.protocol !== 'file:')
      return '';
    var path;
    try { path = decodeURIComponent(url.pathname); } catch (e) { return ''; }
    // Windows file URL 的 pathname 形如 /C:/dev/docs/
    if (/^\/[A-Za-z]:\//.test(path))
      path = path.slice(1);
    var encoded = path.split('/').map(encodeURIComponent).join('/');
    if (encoded.charAt(0) !== '/')
      encoded = '/' + encoded;
    if (encoded.charAt(encoded.length - 1) !== '/')
      encoded += '/';
    return '/__mote/fs' + encoded;
  }

  function installBaseProxy() {
    if (!shell || !document.head)
      return;
    function rewrite() {
      var base = document.querySelector('base');
      if (!base)
        return;
      var dev = devBaseHref(base.getAttribute('href') || base.href || '');
      if (dev && base.getAttribute('href') !== dev)
        base.setAttribute('href', dev);
    }
    rewrite();
    new MutationObserver(rewrite).observe(document.head, {
      childList: true,
      subtree: true,
      attributes: true,
      attributeFilter: ['href']
    });
  }

  installWindowsBridge();
  installMockHost();
  installBaseProxy();
})();
