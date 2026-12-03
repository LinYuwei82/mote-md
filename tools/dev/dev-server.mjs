// Vite 开发态中间件：按 manifest 现场拼接前端分片，并提供开发页面。
//
// 关键约束：
// - JS/CSS 仍由 resources/web/src 下的分片按 manifest 顺序拼接，内容与生产
//   （tools/editor/bundle_editor.cmake / split_editor.py bundle）逐字节一致。
// - 不写 editor.js / editor.css，不引入模块加载器，不改变生产注入方式。
// - 页面只用于开发；生产页面仍由各平台外壳的 WritePage 生成。
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(here, '..', '..');
const webRoot = path.join(repoRoot, 'resources', 'web');
const srcRoot = path.join(webRoot, 'src');
const cssRoot = path.join(srcRoot, 'css');
const fontPath = path.join(repoRoot, 'resources', 'fonts', 'JetBrainsMono-Light.ttf');
const samplePath = path.join(repoRoot, 'resources', 'samples', 'welcome.md');
const bridgePath = path.join(here, 'ipc-bridge.js');

const readManifest = (name) =>
  JSON.parse(fs.readFileSync(path.join(srcRoot, name), 'utf8')).files;

const jsParts = readManifest('editor.manifest.json');
const cssParts = readManifest('css.manifest.json');

const readParts = (dir, files) =>
  Buffer.concat(files.map((file) => fs.readFileSync(path.join(dir, file))));

const bundleJs = () => readParts(srcRoot, jsParts);
const bundleCss = () => readParts(cssRoot, cssParts);

const fontFaceCss = () =>
  "@font-face{font-family:'JetBrains Mono';src:url(\"/__mote/font\") format('truetype');"
  + 'font-weight:300;font-style:normal;font-display:block;}';

const DEV_CSP = "default-src 'self'; "
  + "script-src 'self' 'unsafe-inline'; "
  + "style-src 'self' 'unsafe-inline'; "
  + "img-src 'self' data: blob:; "
  + "font-src 'self' data:; "
  + "connect-src 'self' ws://127.0.0.1:* ws://localhost:* "
  + 'http://127.0.0.1:* http://localhost:*; '
  // core 会先把 <base> 写成文档目录的 file:// URL，页面里的适配器再换成
  // /__mote/fs/；base-uri 必须放行 file:，否则目录切换时 base 更新会被拦掉。
  + "object-src 'none'; base-uri 'self' file:; frame-ancestors 'none'";

const MIME = {
  '.png': 'image/png',
  '.jpg': 'image/jpeg',
  '.jpeg': 'image/jpeg',
  '.gif': 'image/gif',
  '.webp': 'image/webp',
  '.svg': 'image/svg+xml',
  '.css': 'text/css; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.md': 'text/plain; charset=utf-8',
  '.html': 'text/html; charset=utf-8',
  '.ttf': 'font/ttf',
  '.woff2': 'font/woff2',
  '.pdf': 'application/pdf'
};

// 把文档目录变成 dev server 上的只读路径：保留 / 分段，其余按 URL 规则转义。
// 相对图片仍按 <base> 解析到 /__mote/fs/<目录>/，由下面的中间件读盘。
function devBaseHref(directory) {
  const normalized = directory.replace(/\\/g, '/');
  let encoded = normalized.split('/').map(encodeURIComponent).join('/');
  if (!encoded.startsWith('/'))
    encoded = '/' + encoded;
  if (!encoded.endsWith('/'))
    encoded += '/';
  return '/__mote/fs' + encoded;
}

function buildPage(url) {
  let page = fs.readFileSync(path.join(webRoot, 'editor.html'), 'utf8');
  const css = fontFaceCss() + bundleCss().toString('utf8');
  page = page.split('__MOTE_CSS__').join(css);
  page = page.split('__MOTE_MERMAID__')
    .join('window.MOTE_MERMAID_SRC="/mermaid.min.js";');

  const flags = ['window.MOTE_INLINE_PROTO=true;'];
  if (url.searchParams.get('blank') === '1')
    flags.push('window.MOTE_START_BLANK=true;');
  const bridge = fs.readFileSync(bridgePath, 'utf8');
  const scripts = '<script>' + flags.join('') + bridge + '</script>\n'
    + '<script src="/__mote/editor.js"></script>';
  page = page.split('<script>__MOTE_JS__</script>').join(scripts);

  const head = ['<meta http-equiv="Content-Security-Policy" content="' + DEV_CSP + '">'];
  const base = url.searchParams.get('base');
  if (base)
    head.push('<base href="' + devBaseHref(base) + '">');
  head.push('<script type="module" src="/@vite/client"></script>');
  const headEnd = page.indexOf('<head>');
  if (headEnd !== -1) {
    page = page.slice(0, headEnd + 6) + head.join('') + page.slice(headEnd + 6);
  } else {
    page = head.join('') + page;
  }
  return page;
}

function send(res, status, type, body) {
  res.statusCode = status;
  res.setHeader('Content-Type', type);
  res.setHeader('Cache-Control', 'no-store');
  res.setHeader('X-Content-Type-Options', 'nosniff');
  res.end(body);
}

function serveFile(res, file) {
  let stat;
  try {
    stat = fs.statSync(file);
  } catch (e) {
    send(res, 404, 'text/plain; charset=utf-8', 'not found');
    return;
  }
  if (!stat.isFile()) {
    send(res, 404, 'text/plain; charset=utf-8', 'not found');
    return;
  }
  const type = MIME[path.extname(file).toLowerCase()] || 'application/octet-stream';
  res.statusCode = 200;
  res.setHeader('Content-Type', type);
  res.setHeader('Cache-Control', 'no-store');
  res.setHeader('X-Content-Type-Options', 'nosniff');
  fs.createReadStream(file).pipe(res);
}

function devMiddleware() {
  return (req, res, next) => {
    let url;
    try {
      url = new URL(req.url, 'http://127.0.0.1');
    } catch (e) {
      next();
      return;
    }
    if (url.pathname === '/' || url.pathname === '/editor.html') {
      send(res, 200, 'text/html; charset=utf-8', buildPage(url));
      return;
    }
    if (url.pathname === '/__mote/editor.js') {
      send(res, 200, 'text/javascript; charset=utf-8', bundleJs());
      return;
    }
    if (url.pathname === '/__mote/editor.css') {
      send(res, 200, 'text/css; charset=utf-8', bundleCss());
      return;
    }
    if (url.pathname === '/__mote/font') {
      serveFile(res, fontPath);
      return;
    }
    if (url.pathname === '/__mote/sample') {
      serveFile(res, samplePath);
      return;
    }
    if (url.pathname.startsWith('/__mote/fs/')) {
      let target;
      try {
        target = decodeURIComponent(url.pathname.slice('/__mote/fs/'.length));
      } catch (e) {
        send(res, 400, 'text/plain; charset=utf-8', 'bad path');
        return;
      }
      if (!target || target.indexOf('\0') !== -1) {
        send(res, 400, 'text/plain; charset=utf-8', 'bad path');
        return;
      }
      // base 里 /__mote/fs/ 后面是完整的绝对路径；POSIX 去掉前缀后少了开头的 /。
      const absolute = path.isAbsolute(target) ? target : path.resolve('/' + target);
      serveFile(res, absolute);
      return;
    }
    next();
  };
}

function watchSources(server) {
  const isSource = (file) =>
    file.startsWith(srcRoot + path.sep)
    || file === path.join(webRoot, 'editor.html')
    || file === path.join(webRoot, 'mermaid.min.js')
    || file === bridgePath;
  const reload = (file) => {
    if (isSource(file))
      server.ws.send({ type: 'full-reload' });
  };
  server.watcher.on('change', reload);
  server.watcher.on('add', reload);
  server.watcher.on('unlink', reload);
}

export function moteDevPlugin() {
  return {
    name: 'mote-dev',
    configureServer(server) {
      server.middlewares.use(devMiddleware());
      watchSources(server);
    }
  };
}
