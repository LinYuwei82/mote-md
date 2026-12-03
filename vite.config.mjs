// 仅开发态使用：npm run dev / npm run dev:app。
// root 指向 resources/web 是为了让 mermaid.min.js 等静态资源按原路径可取；
// 页面与 editor.js / editor.css 都由 tools/dev/dev-server.mjs 现场生成。
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { defineConfig } from 'vite';
import { moteDevPlugin } from './tools/dev/dev-server.mjs';

const repoRoot = path.dirname(fileURLToPath(import.meta.url));

export default defineConfig({
  root: path.join(repoRoot, 'resources', 'web'),
  appType: 'custom',
  cacheDir: path.join(repoRoot, 'node_modules', '.vite'),
  publicDir: false,
  server: {
    host: '127.0.0.1',
    port: 5173,
    strictPort: true
  },
  plugins: [moteDevPlugin()]
});
