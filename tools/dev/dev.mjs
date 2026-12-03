// 开发态启动器：先起 Vite dev server，再按需拉起 MoteFenestra / MoteFenestraWin。
//
//   npm run dev                 只起 dev server（可在普通浏览器打开）
//   npm run dev:app             起 server + 本机已构建的外壳
//   MOTE_APP=/path/to/app npm run dev:app -- <文档路径>
//
// 外壳通过环境变量 MOTE_DEV_URL 切到 dev server；不设置时仍走生产页面生成。
import fs from 'node:fs';
import path from 'node:path';
import process from 'node:process';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { createServer } from 'vite';

const here = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(here, '..', '..');

const args = process.argv.slice(2);
const serverOnly = args.includes('--server-only');
const appFlag = args.findIndex((arg) => arg === '--app' || arg.startsWith('--app='));
let appPath = process.env.MOTE_APP || '';
if (appFlag !== -1) {
  if (args[appFlag].startsWith('--app='))
    appPath = args[appFlag].slice('--app='.length);
  else
    appPath = args[appFlag + 1] || '';
}
const appArgs = args.filter((arg, index) => {
  if (arg === '--server-only')
    return false;
  if (appFlag === -1)
    return true;
  return index !== appFlag && index !== appFlag + 1;
});

function defaultAppPath() {
  const candidates = [];
  if (process.platform === 'darwin') {
    candidates.push(path.join(repoRoot, 'build', 'fenestra', 'MoteFenestra.app',
      'Contents', 'MacOS', 'MoteFenestra'));
  } else if (process.platform === 'win32') {
    // Visual Studio 多配置生成器把 exe 放在 Release/ 下。
    candidates.push(path.join(repoRoot, 'build', 'fenestra-win2', 'Release',
      'MoteFenestraWin.exe'));
    candidates.push(path.join(repoRoot, 'build', 'fenestra-win2', 'MoteFenestraWin.exe'));
  }
  return candidates.find((candidate) => fs.existsSync(candidate)) || candidates[0] || '';
}

if (!appPath)
  appPath = defaultAppPath();

const server = await createServer({
  configFile: path.join(repoRoot, 'vite.config.mjs')
});
await server.listen();
const devUrl = server.resolvedUrls?.local?.[0] || 'http://127.0.0.1:5173/';
console.log('[mote-dev] dev server: ' + devUrl);
console.log('[mote-dev] 页面参数：?shell=win|mac（IPC 适配）、?base=<文档目录>（<base> 代理）');

let child = null;
if (serverOnly) {
  // 交给 Vite 的进程级信号处理。
} else if (!appPath || !fs.existsSync(appPath)) {
  console.log('[mote-dev] 未找到外壳：' + (appPath || '(当前平台无默认路径)'));
  console.log('[mote-dev] 可用 MOTE_APP=/path/to/MoteFenestra npm run dev:app 指定；'
    + '现在只保留 dev server。');
} else {
  console.log('[mote-dev] 启动外壳：' + appPath);
  child = spawn(appPath, appArgs, {
    env: { ...process.env, MOTE_DEV_URL: devUrl },
    stdio: 'inherit'
  });
  child.on('exit', async (code) => {
    await server.close();
    process.exit(code === null ? 0 : code);
  });
}

async function shutdown() {
  if (child && child.exitCode === null)
    child.kill();
  await server.close();
  process.exit(0);
}

process.on('SIGINT', shutdown);
process.on('SIGTERM', shutdown);
