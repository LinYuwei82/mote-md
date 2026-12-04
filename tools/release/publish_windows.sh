#!/usr/bin/env bash
# Mote · Windows 在线更新发布（OSS 清单，更新清单 Schema v2）
#
# 输入：绿色包 zip（必需）+ 安装包 setup.exe（可选）
# 动作：生成 Ed25519 签名的 manifest.json（v2）+ 同源 manifest.sig 信封 → 上传 → 线上门禁
#
# 与 macOS 的分工：
#   Windows 不用 Sparkle，客户端（shell/win/updater_win.cpp）自己读 manifest.json、
#   验 Ed25519 签名、下载、校验 SHA256、静默安装 / 提示手动替换。
#   artifacts.setup 存在时优先安装版静默升级；否则回落到 artifacts.portable 绿色包。
#
# 目录约定（v2 命名：<product>-<version>-<os>-<arch>-<type>.<ext>）：
#   oss://<bucket>/mote/mote-<ver>-win64-portable.zip
#   oss://<bucket>/mote/mote-<ver>-win64-setup.exe   （可选）
#   oss://<bucket>/mote/updates/stable/manifest.json
#
# 构建号：v2 清单 windows 平台必须带 build（客户端同版本比对构建号）。正式发布时
# build = tag <project>-v<semver>+<build> 里的 build，必须等于 Windows 侧编译时的
# -DMOTE_BUILD。未显式传 BUILD 时读本项目根 BUILD.txt（2026-12-01 起不再用
# gen_build.py 从 git 计数或线上清单推算）。
#
# 用法：
#   tools/release/publish_windows.sh                          # 读本项目根 BUILD.txt
#   BUILD=42 tools/release/publish_windows.sh                 # 显式指定 build（须与 tag/二进制一致）
#   BUILD=42 ZIP_PATH=/path/to/portable.zip \
#   SETUP_PATH=/path/to/setup.exe tools/release/publish_windows.sh
#   BUILD=42 NOTES_URL=https://... tools/release/publish_windows.sh
#   BUILD=42 ROLLOUT_PERCENT=10 tools/release/publish_windows.sh
#   BUILD=42 tools/release/publish_windows.sh                       # 默认 fenestra 壳绿色包
#   BUILD=42 WIN_UPDATE_MODE=legacy tools/release/publish_windows.sh # 回退旧壳发布
#   BUILD=42 HOTFIX_REASON="崩溃热修，macOS 包顺延" tools/release/publish_windows.sh
#                                                   # 单平台热修：显式声明两平台 build 漂移
#   BUILD=42 MANDATORY=1 MANDATORY_REASON=SECURITY \
#     tools/release/publish_windows.sh

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$REPO_ROOT"

VERSION_SOURCE="$REPO_ROOT/VERSION.txt"
VERSION="${VERSION:-$(tr -d '[:space:]' < "$VERSION_SOURCE")}"
[ -n "$VERSION" ] || { echo "无法确定 VERSION（$VERSION_SOURCE）" >&2; exit 1; }
echo "项目：mote"
echo "版本来源：$VERSION_SOURCE = $VERSION"

CHANNEL="${CHANNEL:-stable}"
case "$CHANNEL" in stable|beta) ;; *) echo "CHANNEL 必须是 stable/beta" >&2; exit 2 ;; esac

# Windows 壳形态：joint-flip 后默认 fenestra（见 docs/设计-joint-flip-windows默认发布链翻转.md）；
# legacy 仅作回退通道。guard preflight 会额外门禁绿色包内 WebView2Loader.dll 随包，
# 且下面断言发布意图与构建缓存 MOTE_FENESTRA_SHELL 一致（分形态错配直接红）。
WIN_UPDATE_MODE="${WIN_UPDATE_MODE:-fenestra}"
case "$WIN_UPDATE_MODE" in legacy|fenestra) ;; *) echo "WIN_UPDATE_MODE 必须是 legacy/fenestra" >&2; exit 2 ;; esac

# 壳形态一致性断言：guard 的 loader 同层门禁分不出壳形态（旧壳 zip 也带 loader），
# 「构建 fenestra / 发布 legacy」这类错配必须变红。缓存缺失时跳过，由 guard 兜底。
WIN_CMAKE_CACHE="$REPO_ROOT/build/windows/CMakeCache.txt"
if [ -f "$WIN_CMAKE_CACHE" ]; then
  if grep -q 'MOTE_FENESTRA_SHELL:BOOL=ON' "$WIN_CMAKE_CACHE"; then cache_form=fenestra; else cache_form=legacy; fi
  if [ "$cache_form" != "$WIN_UPDATE_MODE" ]; then
    echo "WIN_UPDATE_MODE=$WIN_UPDATE_MODE 与构建缓存壳形态（MOTE_FENESTRA_SHELL → $cache_form）不一致：请用匹配形态，或重新构建目标壳" >&2
    exit 1
  fi
fi

# 构建号：CI 由发布 tag 解析后通过 BUILD 传入；本地缺省时只读本项目根 BUILD.txt，
# 不再从 git 计数或线上清单推算（2026-12-01 起三项目各自计数）。
BUILD_FILE="$REPO_ROOT/BUILD.txt"
if [ -n "${BUILD:-}" ]; then
  [[ "$BUILD" =~ ^[0-9]+$ ]] || { echo "用户显式传的 BUILD 非法：${BUILD}" >&2; exit 1; }
  BUILD_SOURCE="BUILD 环境变量"
else
  [ -f "$BUILD_FILE" ] || { echo "找不到构建号来源：$BUILD_FILE" >&2; exit 1; }
  BUILD="$(tr -d '[:space:]' < "$BUILD_FILE")"
  [[ "$BUILD" =~ ^[0-9]+$ ]] || { echo "BUILD.txt 必须是纯数字：${BUILD}" >&2; exit 1; }
  BUILD_SOURCE="$BUILD_FILE"
fi
echo "构建来源：$BUILD_SOURCE = $BUILD"

CDN_DOMAIN="${CDN_DOMAIN:-https://dl.xiaotu.online}"
PRODUCT_DIR="${PRODUCT_DIR:-mote}"
MIN_OS="${MIN_OS:-10.0}"
KEY_ID="${KEY_ID:-2026-11}"
SKIP_UPLOAD="${SKIP_UPLOAD:-false}"
# 单平台热修的显式声明：给了变量就必须给实质原因（早拒，别等清单生成完才报错）。
HOTFIX_REASON="${HOTFIX_REASON:-}"
if [ -n "$HOTFIX_REASON" ] && [ -z "${HOTFIX_REASON//[[:space:]]/}" ]; then
  echo "HOTFIX_REASON 不能只含空白：要么给实质原因，要么别设" >&2
  exit 2
fi
OSS_ENV_FILE="${OSS_ENV_FILE:-$HOME/.config/xiaotu-updates/.env}"
SIGN_KEY="${SIGN_KEY:-$HOME/.config/mote-updates/ed25519_seed.b64}"
[ -f "$SIGN_KEY" ] || { echo "v2 清单签名种子不存在：$SIGN_KEY" >&2; exit 1; }
NOTES_URL="${NOTES_URL:-}"
# notes_url 会原样写进清单并被客户端打开，必须是绝对 http(s) 地址；
# 相对路径（如 /mote/release-notes-x.html）会让「查看完整更新说明…」打不开
if [ -n "$NOTES_URL" ]; then
  case "$NOTES_URL" in
    http://*|https://*) ;;
    *) echo "NOTES_URL 必须是绝对 http(s) 地址：$NOTES_URL" >&2; exit 2 ;;
  esac
fi
# 未显式指定时，若仓库里有 docs/release-notes-<版本>.html 就自动带上并上传；
# 缺页则不写 notes_url，避免客户端出现死链。
NOTES_FILE=""
if [ -z "$NOTES_URL" ] && [ -f "$REPO_ROOT/docs/release-notes-$VERSION.html" ]; then
  NOTES_FILE="$REPO_ROOT/docs/release-notes-$VERSION.html"
  NOTES_URL="$CDN_DOMAIN/$PRODUCT_DIR/release-notes-$VERSION.html"
fi

# ---- 灰度与强制更新（可选，默认全量 + 非强制；与 publish_macos.sh 同一口径）----
# 校验在 tools/release/publish_args.py（三仓库共享，由 sync_guard.sh 同步），这里只收集参数
PUBLISH_ARGS_SH="$(python3 "$REPO_ROOT/tools/release/publish_args.py" validate \
  --product mote \
  --rollout "${ROLLOUT_PERCENT:-100}" \
  --mandatory "${MANDATORY:-0}" \
  --mandatory-reason "${MANDATORY_REASON:-}" \
  --mandatory-deadline "${MANDATORY_DEADLINE:-}" \
  --emit sh)" || exit 2
eval "$PUBLISH_ARGS_SH"
if [ "$MANDATORY_ON" = "1" ]; then
  echo "更新策略：灰度 ${ROLLOUT_PERCENT}% · 强制更新（${MANDATORY_REASON}${MANDATORY_DEADLINE:+，截止 ${MANDATORY_DEADLINE}}）"
else
  echo "更新策略：灰度 ${ROLLOUT_PERCENT}% · 非强制"
fi

# ---- 定位产物 ----
ZIP_PATH="${ZIP_PATH:-$REPO_ROOT/dist/Mote-$VERSION-win64-portable.zip}"
SETUP_PATH="${SETUP_PATH:-}"

if [ ! -f "$ZIP_PATH" ]; then
  # 兼容打包脚本的默认产物名 dist/Mote-Windows.zip
  ZIP_PATH="$(find "$REPO_ROOT/dist" -maxdepth 1 -name "Mote*.zip" | head -1 || true)"
fi
[ -n "$ZIP_PATH" ] && [ -f "$ZIP_PATH" ] || { echo "绿色包 zip 不存在：$ZIP_PATH" >&2; exit 1; }

if [ -z "$SETUP_PATH" ] || [ ! -f "$SETUP_PATH" ]; then
  SETUP_PATH="$(find "$REPO_ROOT/dist" -maxdepth 1 -iname "*setup*.exe" | head -1 || true)"
fi

# v2 安装包命名：<product>-<version>-<os>-<arch>-<type>.<ext>；本地产物名不变，远端按 v2 命名
V2_ZIP_NAME="mote-$VERSION-win64-portable.zip"
V2_SETUP_NAME="mote-$VERSION-win64-setup.exe"
ZIP_SIZE="$(stat -f %z "$ZIP_PATH")"
ZIP_SHA256="$(shasum -a 256 "$ZIP_PATH" | awk '{print $1}')"
ZIP_URL="$CDN_DOMAIN/$PRODUCT_DIR/$V2_ZIP_NAME"

MANIFEST_KEY="$PRODUCT_DIR/updates/$CHANNEL/manifest.json"
MANIFEST_URL="$CDN_DOMAIN/$MANIFEST_KEY"
ENVELOPE_LOCAL="$REPO_ROOT/dist/manifest.sig"
ENVELOPE_KEY="$PRODUCT_DIR/updates/$CHANNEL/manifest.sig"
ENVELOPE_URL="$CDN_DOMAIN/$ENVELOPE_KEY"

echo "===== Mote Windows 发布 · $VERSION / build $BUILD / $CHANNEL ====="
echo "绿色包：    $ZIP_PATH ($ZIP_SIZE B)"
echo "远端名（v2）：$V2_ZIP_NAME"
echo "SHA256：    $ZIP_SHA256"
if [ -n "$SETUP_PATH" ] && [ -f "$SETUP_PATH" ]; then
  SETUP_SIZE="$(stat -f %z "$SETUP_PATH")"
  SETUP_SHA256="$(shasum -a 256 "$SETUP_PATH" | awk '{print $1}')"
  SETUP_URL="$CDN_DOMAIN/$PRODUCT_DIR/$V2_SETUP_NAME"
  echo "安装包：    $SETUP_PATH ($SETUP_SIZE B)"
  echo "Setup SHA256：$SETUP_SHA256"
else
  SETUP_PATH=""; SETUP_SIZE=""; SETUP_SHA256=""; SETUP_URL=""
  echo "安装包：    （未提供，仅发布绿色包）"
fi
echo "清单地址：  $MANIFEST_URL"

MANIFEST_V2_PY="$REPO_ROOT/tools/release/manifest_v2.py"
MANIFEST_LOCAL="$REPO_ROOT/dist/manifest.json"
# 另一平台段在线上：每次都先拉线上清单覆盖本地，再用 --prev 合并后整体重签。
# 直接拿持久化的本地 dist/manifest.json 当 --prev 会把旧平台段写回线上。
if curl -fsSL "$MANIFEST_URL" -o "$MANIFEST_LOCAL.tmp" 2>/dev/null && [ -s "$MANIFEST_LOCAL.tmp" ]; then
  mv "$MANIFEST_LOCAL.tmp" "$MANIFEST_LOCAL"
else
  rm -f "$MANIFEST_LOCAL.tmp"
  echo "  警告：未能从线上获取 manifest.json，回退使用本地副本（可能含旧平台段）" >&2
fi

# ---- ① 生成 manifest.json（v2，Ed25519 签名）----
echo ""
echo "===== ① 生成 manifest.json（v2）"
MANIFEST_ARGS=(
  generate
  --product "$PRODUCT_DIR"
  --channel "$CHANNEL"
  --platform windows
  --version "$VERSION"
  --build "$BUILD"
  --min-os "$MIN_OS"
  --key-id "$KEY_ID"
  --artifact "portable=$ZIP_PATH"
  --key "$SIGN_KEY"
  --out "$MANIFEST_LOCAL"
)
if [ -n "$SETUP_PATH" ] && [ -f "$SETUP_PATH" ]; then
  MANIFEST_ARGS+=(--artifact "setup=$SETUP_PATH")
fi
MANIFEST_ARGS+=(--rollout "$ROLLOUT_PERCENT")
if [ "$MANDATORY_ON" = "1" ]; then
  MANIFEST_ARGS+=(--mandatory --mandatory-reason "$MANDATORY_REASON")
  [ -n "$MANDATORY_DEADLINE" ] && MANIFEST_ARGS+=(--mandatory-deadline "$MANDATORY_DEADLINE")
fi
[ -n "$NOTES_URL" ] && MANIFEST_ARGS+=(--notes-url "$NOTES_URL")
[ -s "$MANIFEST_LOCAL" ] && MANIFEST_ARGS+=(--prev "$MANIFEST_LOCAL")
python3 "$MANIFEST_V2_PY" "${MANIFEST_ARGS[@]}"

echo "  已生成：$MANIFEST_LOCAL"
[ -n "$NOTES_URL" ] && echo "  notes_url: $NOTES_URL" || echo "  notes_url: (未设置)"
PUB_HEX="$(python3 "$MANIFEST_V2_PY" pubkey --key "$SIGN_KEY" | sed 's/.*：//')"
python3 "$REPO_ROOT/tools/release/manifest_envelope.py" generate \
  --manifest "$MANIFEST_LOCAL" --out "$ENVELOPE_LOCAL" --key "$SIGN_KEY"

# ---- ② 发布门禁（三仓库共用 tools/release/guard.py，v2 规则）----
GUARD_PY="${GUARD_PY:-$REPO_ROOT/tools/release/guard.py}"
GUARD_ARGS=(
  --product "$PRODUCT_DIR" --kind win --channel "$CHANNEL"
  --win-update "$WIN_UPDATE_MODE"
  --manifest "$MANIFEST_LOCAL" --pub-hex "$PUB_HEX" --build "$BUILD"
# 注：guard.py 已移除 --schema 参数（argparse 无此选项），强制 v2
)
if [ -n "$SETUP_PATH" ] && [ -f "$SETUP_PATH" ]; then
  GUARD_ARGS+=(--file "$SETUP_PATH" --name "$V2_SETUP_NAME"
               --zip "$ZIP_PATH" --zip-name "$V2_ZIP_NAME")
else
  GUARD_ARGS+=(--file "$ZIP_PATH" --name "$V2_ZIP_NAME")
fi
[ "$SKIP_UPLOAD" = "true" ] && GUARD_ARGS+=(--offline)
# 漂移放行只在这一处注入：preflight 与 verify-live 共用 GUARD_ARGS，
# 漏一处就会出现「产物已上传、verify-live 才炸」的半发布。
if [ -n "$HOTFIX_REASON" ]; then
  GUARD_ARGS+=(--allow-build-drift)
  echo "HOTFIX 显式放行：product=$PRODUCT_DIR platform=win version=$VERSION build=$BUILD reason=$HOTFIX_REASON"
fi
echo ""
echo "===== ② 发布门禁"
python3 "$GUARD_PY" preflight "${GUARD_ARGS[@]}"

# ---- ③ 上传 OSS ----
oss_upload() {
  local LP="$1" OK="$2" CC="$3" CT="$4"
  "$OSS_PY" - "$OSS_BUCKET" "$OSS_REGION" "$OSS_ACCESS_KEY_ID" "$OSS_ACCESS_KEY_SECRET" \
    "$LP" "$OK" "$CC" "$CT" <<'PY_EOF'
import sys, oss2
bucket, region, ak, sk, lp, ok, cc, ct = sys.argv[1:]
endpoint = f"https://oss-{region}.aliyuncs.com"
bkt = oss2.Bucket(oss2.Auth(ak, sk), endpoint, bucket)
with open(lp, "rb") as f:
    bkt.put_object(ok, f, headers={"Cache-Control": cc, "Content-Type": ct})
print(f"  ✓ {ok}  ({ct}, {cc})")
PY_EOF
}

if [ "$SKIP_UPLOAD" = "true" ]; then
  echo ""
  echo "===== ③ [SKIP_UPLOAD] 跳过上传"
else
  echo ""
  echo "===== ③ 上传"
  [ -f "$OSS_ENV_FILE" ] || { echo "缺少 OSS 凭据文件：$OSS_ENV_FILE" >&2; exit 1; }
  set -a; . "$OSS_ENV_FILE"; set +a
  for v in OSS_ACCESS_KEY_ID OSS_ACCESS_KEY_SECRET OSS_BUCKET OSS_REGION; do
    eval "[ -n \"\${$v:-}\" ]" || { echo "缺少环境变量 $v" >&2; exit 1; }
  done
  OSS_PY="${OSS_PY:-$HOME/.venv-oss/bin/python}"
  [ -x "$OSS_PY" ] || { echo "缺少 oss2 环境：$OSS_PY" >&2; exit 1; }
  oss_upload "$ZIP_PATH" "$PRODUCT_DIR/$V2_ZIP_NAME" \
    "public, max-age=31536000, immutable" "application/zip"
  if [ -n "$SETUP_PATH" ] && [ -f "$SETUP_PATH" ]; then
    oss_upload "$SETUP_PATH" "$PRODUCT_DIR/$V2_SETUP_NAME" \
      "public, max-age=31536000, immutable" "application/octet-stream"
  fi
  if [ -n "$NOTES_FILE" ]; then
    oss_upload "$NOTES_FILE" "$PRODUCT_DIR/release-notes-$VERSION.html" \
      "public, max-age=3600" "text/html; charset=utf-8"
  fi
  oss_upload "$MANIFEST_LOCAL" "$MANIFEST_KEY" \
    "no-cache, max-age=60" "application/json"
  oss_upload "$ENVELOPE_LOCAL" "$ENVELOPE_KEY" \
    "no-cache, max-age=60" "application/json"
fi

# ---- ④ 线上校验 ----
echo ""
echo "===== ④ 线上校验"
if [ "$SKIP_UPLOAD" = "true" ]; then
  echo "  （跳过）本地清单：$MANIFEST_LOCAL"
  echo "  （跳过）本地信封：$ENVELOPE_LOCAL"
  python3 "$REPO_ROOT/tools/release/manifest_envelope.py" verify \
    --envelope "$ENVELOPE_LOCAL" --manifest "$MANIFEST_LOCAL" --key "$SIGN_KEY"
else
  CODE="$(curl -s -o /tmp/mote-win-manifest-check.json -w '%{http_code}' "$MANIFEST_URL")"
  echo "  GET $MANIFEST_URL → HTTP $CODE"
  if [ "$CODE" = "200" ] \
    && grep -q "\"version\":[[:space:]]*\"$VERSION\"" /tmp/mote-win-manifest-check.json \
    && grep -q "\"sha256\":[[:space:]]*\"$ZIP_SHA256\"" /tmp/mote-win-manifest-check.json; then
    echo "  ✓ 线上 manifest.json 版本与 SHA256 均与产物一致"
  else
    echo "  ✗ 线上 manifest.json 异常，请检查上传结果（OSS 直连无 CDN，源站即时生效）"
  fi
  CODE="$(curl -s -o /tmp/mote-win-manifest-check.sig -w '%{http_code}' "$ENVELOPE_URL")"
  echo "  GET $ENVELOPE_URL → HTTP $CODE"
  if [ "$CODE" != "200" ]; then
    echo "  ✗ 线上 manifest.sig 不可访问；发布判失败，请按回滚 Runbook 立即补齐双清单" >&2
    rm -f /tmp/mote-win-manifest-check.sig /tmp/mote-win-manifest-check.json
    exit 1
  fi
  if ! curl -fsS "$MANIFEST_URL" -o /tmp/mote-win-manifest-check.json; then
    echo "  ✗ 无法重新下载线上 manifest.json，不能完成双格式一致性校验" >&2
    rm -f /tmp/mote-win-manifest-check.sig /tmp/mote-win-manifest-check.json
    exit 1
  fi
  if ! python3 "$REPO_ROOT/tools/release/manifest_envelope.py" verify \
      --envelope /tmp/mote-win-manifest-check.sig \
      --manifest /tmp/mote-win-manifest-check.json --key "$SIGN_KEY"; then
    echo "  ✗ 线上 manifest.sig 签名或双格式一致性异常；发布判失败，请按回滚 Runbook 修复" >&2
    rm -f /tmp/mote-win-manifest-check.sig /tmp/mote-win-manifest-check.json
    exit 1
  fi
  echo "  ✓ 线上 manifest.sig 签名及与 manifest.json 的一致性通过"
  rm -f /tmp/mote-win-manifest-check.sig /tmp/mote-win-manifest-check.json
  echo "  -- 统一门禁 verify-live --"
  python3 "$GUARD_PY" verify-live "${GUARD_ARGS[@]}"
fi

echo ""
echo "================ 完成 ================"
echo "版本 / build： $VERSION / $BUILD"
GIT_HASH="$(git rev-parse --short HEAD 2>/dev/null || echo "unknown")"
echo "commit：       $GIT_HASH"
echo "绿色包：    $ZIP_URL"
echo "安装包：    ${SETUP_URL:-（无）}"
echo "SHA256：    $ZIP_SHA256"
echo "manifest.json：$MANIFEST_URL"
