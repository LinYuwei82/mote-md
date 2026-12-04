#!/usr/bin/env bash
# Mote · macOS 在线更新发布（更新清单 Schema v2）
#
# 默认 MAC_UPDATE_MODE=fenestra：输入签名公证后的 DMG + 顶层 .app zip
#   （tools/package/package_fenestra_macos.sh 产出），只签 manifest v2；
#   Fenestra 客户端下载 zip、校验 SHA256、交换 .app 并重启。
# MAC_UPDATE_MODE=sparkle：仅用于旧 Mote 壳历史回滚，额外生成/上传 appcast，
#   并要求 Sparkle 私钥与 sign_update。当前 Fenestra 发布链不使用该模式。
#
# 动作：生成 manifest.json（v2）→ 上传 dl.xiaotu.online → 校验线上可读
#
# 两个清单的分工：
#   appcast.xml    给 Sparkle 用：下载地址 + EdDSA 签名，Sparkle 验签后才安装（不在 v2 范围）
#   manifest.json  统一 Schema v2 清单：platforms.macos + Ed25519 签名（旧客户端/下载页）
#   manifest.sig   同源独立信封：payload 为去除 signature 的 canonical v2 正文（新客户端优先）
# v1 清单（latest.json / windows.json）已于 2026-11-18 全量删除；
# 两种 mac 模式均生成/上传 manifest.json + manifest.sig；legacy sparkle 额外生成 appcast.xml。
#
# 目录约定（与 index.html 现有下载路径同源）：
#   oss://<bucket>/mote/mote-<ver>-macos-arm64.dmg            长缓存 immutable（v2 命名）
#   oss://<bucket>/mote/mote-<ver>-macos-arm64.zip            Fenestra 自动更新包（同上）
#   oss://<bucket>/mote/updates/stable/manifest.json           60 秒缓存
#   oss://<bucket>/mote/updates/stable/manifest.sig            60 秒缓存，新版优先
#   oss://<bucket>/mote/updates/stable/appcast.xml             仅 legacy Sparkle 回滚
#   oss://<bucket>/mote/release-notes-<ver>.html               3600 秒缓存（仓库存在说明页时）
# 对外地址：
#   https://dl.xiaotu.online/mote/updates/stable/manifest.json  ← 两种壳的自研检查读取
#   https://dl.xiaotu.online/mote/updates/stable/appcast.xml    ← 仅旧壳 SUFeedURL
#   https://dl.xiaotu.online/mote/release-notes-<ver>.html      ← 清单 notes_url
#
# 说明页：未传 NOTES_URL 时自动检测 docs/release-notes-<ver>.html，上传并写进清单；
#         传了 NOTES_URL 则以传入的绝对地址为准（页面需自行保证可访问）。
#
# 依赖：python3 + oss2、spctl；仅 legacy sparkle 模式需要 sign_update
#
# 用法：
#   tools/release/publish_macos.sh                    # Fenestra 完整发布（默认全量）
#   MAC_UPDATE_MODE=sparkle tools/release/publish_macos.sh  # 旧壳历史回滚发布
#   SKIP_UPLOAD=true tools/release/publish_macos.sh   # 只本地生成清单，不碰 OSS
#   DMG_PATH=/path/to/x.dmg tools/release/publish_macos.sh
#   ROLLOUT_PERCENT=10 tools/release/publish_macos.sh # 灰度 10%
#   MANDATORY=1 MANDATORY_REASON=SECURITY MANDATORY_DEADLINE=2026-12-01T00:00:00Z \
#     tools/release/publish_macos.sh                  # 强制更新
#   HOTFIX_REASON="崩溃热修，Windows 包顺延" tools/release/publish_macos.sh
#                                                   # 单平台热修：显式声明两平台 build 漂移

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$REPO_ROOT"

VERSION_SOURCE="$REPO_ROOT/VERSION.txt"
VERSION="$(tr -d '[:space:]' < "$VERSION_SOURCE")"
[ -n "$VERSION" ] || { echo "无法从 $VERSION_SOURCE 读取版本号" >&2; exit 1; }
echo "项目：mote"
echo "版本来源：$VERSION_SOURCE = $VERSION"

# 构建号：纯数字、单调递增。必须与 package_macos.sh 构建时注入 Info.plist 的值一致，
# 否则客户端 Sparkle 版本比较 / 自研清单 build 比对会出问题。
# 计数来源单一化（2026-12-01 起）：正式发布显式传 MOTE_BUILD；
# 未传时只读本项目根 BUILD.txt，不再从 git 计数或线上清单推算。
BUILD_FILE="$REPO_ROOT/BUILD.txt"
if [ -n "${MOTE_BUILD:-}" ]; then
  BUILD="$MOTE_BUILD"
  BUILD_SOURCE="MOTE_BUILD 环境变量"
  [[ "$BUILD" =~ ^[0-9]+$ ]] || { echo "MOTE_BUILD 必须是纯数字：$BUILD" >&2; exit 1; }
else
  [ -f "$BUILD_FILE" ] || { echo "找不到构建号来源：$BUILD_FILE" >&2; exit 1; }
  BUILD="$(tr -d '[:space:]' < "$BUILD_FILE")"
  BUILD_SOURCE="$BUILD_FILE"
  [[ "$BUILD" =~ ^[0-9]+$ ]] || { echo "BUILD.txt 必须是纯数字：$BUILD" >&2; exit 1; }
fi
echo "构建来源：$BUILD_SOURCE = $BUILD"

MAC_UPDATE_MODE="${MAC_UPDATE_MODE:-fenestra}"
case "$MAC_UPDATE_MODE" in
  fenestra|sparkle) ;;
  *) echo "MAC_UPDATE_MODE 必须是 fenestra/sparkle" >&2; exit 2 ;;
esac
if [ "$MAC_UPDATE_MODE" = "sparkle" ]; then
  echo "⚠️  legacy Sparkle 发布模式：仅用于旧 Mote 壳历史回滚，不是当前 Fenestra 发布链"
  DMG_PATH="${DMG_PATH:-$REPO_ROOT/dist/Mote-macOS-native-$VERSION.dmg}"
else
  DMG_PATH="${DMG_PATH:-$REPO_ROOT/dist/Mote-Fenestra-macOS-native-$VERSION.dmg}"
  ZIP_PATH="${ZIP_PATH:-${DMG_PATH%.dmg}.zip}"
fi
[ -f "$DMG_PATH" ] || { echo "DMG 不存在：$DMG_PATH" >&2; exit 1; }

SIGN_KEY="${SIGN_KEY:-$HOME/.config/mote-updates/ed25519_seed.b64}"
[ -f "$SIGN_KEY" ] || { echo "更新签名私钥不存在：$SIGN_KEY" >&2; exit 1; }

if [ "$MAC_UPDATE_MODE" = "sparkle" ]; then
  # Sparkle appcast 必须用「包内 SUPublicEDKey 对应的私钥」签名：即 sparkle_ed25519_seed，
  # 与 v2 清单签名种子（ed25519_seed）是两把不同的 key。不要合并这两把 key。
  SPARKLE_KEY="${SPARKLE_KEY:-$HOME/.config/mote-updates/sparkle_ed25519_seed.b64}"
  [ -f "$SPARKLE_KEY" ] || { echo "Sparkle 签名私钥不存在：$SPARKLE_KEY" >&2; exit 1; }
fi

CHANNEL="${CHANNEL:-stable}"
case "$CHANNEL" in stable|beta) ;; *) echo "CHANNEL 必须是 stable/beta" >&2; exit 2 ;; esac

CDN_DOMAIN="${CDN_DOMAIN:-https://dl.xiaotu.online}"
PRODUCT_DIR="${PRODUCT_DIR:-mote}"
MIN_OS="${MIN_OS:-14.0}"
SKIP_UPLOAD="${SKIP_UPLOAD:-false}"
# 单平台热修的显式声明：给了变量就必须给实质原因（早拒，别等清单生成完才报错）。
HOTFIX_REASON="${HOTFIX_REASON:-}"
if [ -n "$HOTFIX_REASON" ] && [ -z "${HOTFIX_REASON//[[:space:]]/}" ]; then
  echo "HOTFIX_REASON 不能只含空白：要么给实质原因，要么别设" >&2
  exit 2
fi
OSS_ENV_FILE="${OSS_ENV_FILE:-$HOME/.config/xiaotu-updates/.env}"
NOTES_URL="${NOTES_URL:-}"
# notes_url 会原样写进清单并被客户端打开，必须是绝对 http(s) 地址；
# 相对路径（如 /mote/release-notes-x.html）会让「查看完整更新说明…」打不开
if [ -n "$NOTES_URL" ]; then
  case "$NOTES_URL" in
    http://*|https://*) ;;
    *) echo "NOTES_URL 必须是绝对 http(s) 地址：$NOTES_URL" >&2; exit 2 ;;
  esac
fi
# 未显式指定时，优先找 docs/release-notes-<版本>.html；没有 .html 但有 .md 时
# 自动用 Python markdown 库转成 .html 到 docs/ 目录（客户端浏览器需要 html 渲染）。
# 两个平台的清单都写同一个 <product>/release-notes-<版本>.html 地址。
# 没有说明页则不写 notes_url，避免客户端出现死链。
NOTES_FILE=""
find_notes_file() {
  local ver md_file html_file
  ver="$1"
  md_file="$REPO_ROOT/docs/release-notes-$ver.md"
  html_file="$REPO_ROOT/docs/release-notes-$ver.html"
  # 若 html 不存在，或 html 比 md 旧（用户改了 md 但没删 html），则用 md 重新生成
  if [ ! -f "$html_file" ] || { [ -f "$md_file" ] && [ "$md_file" -nt "$html_file" ]; }; then
    if [ -f "$md_file" ]; then
      if python3 -c 'import markdown' 2>/dev/null; then
        python3 - "$md_file" "$html_file" <<'PYEOF'
import markdown, sys
md_path, html_path = sys.argv[1], sys.argv[2]
css = """
body{font-family:-apple-system,"PingFang SC","Microsoft YaHei",sans-serif;
     max-width:720px;margin:40px auto;padding:0 20px;line-height:1.7;color:#222}
h1{border-bottom:2px solid #eee;padding-bottom:8px}
h2{margin-top:1.5em;color:#111}
table{border-collapse:collapse;width:100%;margin:1em 0}
th,td{border:1px solid #ddd;padding:8px 12px;text-align:left}
th{background:#f6f8fa}
code{background:#f0f0f0;padding:1px 6px;border-radius:3px;font-size:.9em}
pre{background:#f6f8fa;padding:12px 16px;border-radius:6px;overflow-x:auto}
pre code{background:none;padding:0}
blockquote{border-left:4px solid #ddd;margin:1em 0;padding:0 16px;color:#666}
"""
md = open(md_path, encoding='utf-8').read()
body = markdown.markdown(md, extensions=['tables','fenced_code'])
full = f'<!DOCTYPE html><html><head><meta charset="utf-8"><style>{css}</style></head><body>{body}</body></html>'
open(html_path, 'w', encoding='utf-8').write(full)
PYEOF
        echo "  (md → html 自动生成 $html_file)" >&2
      else
        echo "⚠️  有 release-notes-$ver.md 但缺 Python markdown 库，跳过转换" >&2
        return 1
      fi
    fi
  fi
  [ -f "$html_file" ] && echo "$html_file"
}
if [ -z "$NOTES_URL" ]; then
  NOTES_FILE="$(find_notes_file "$VERSION" || true)"
  if [ -n "$NOTES_FILE" ]; then
    NOTES_URL="$CDN_DOMAIN/$PRODUCT_DIR/release-notes-$VERSION.html"
  fi
fi

# ---- 灰度与强制更新（可选，默认全量 + 非强制）----
# ROLLOUT_PERCENT=1..100：只对命中分桶的客户端下发（算法见 docs/更新清单Schema-v2.md §6.1）
# MANDATORY=1：强制更新，必须给 MANDATORY_REASON 四类之一；MANDATORY_DEADLINE 可选（ISO 8601 UTC）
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
  echo "更新策略：灰度 ${ROLLOUT_PERCENT}%（分桶见文档 §6.1）· 强制更新（${MANDATORY_REASON}${MANDATORY_DEADLINE:+，截止 ${MANDATORY_DEADLINE}}）"
else
  echo "更新策略：灰度 ${ROLLOUT_PERCENT}% · 非强制"
fi

# ---- 定位 sign_update（仅旧壳 Sparkle 回滚）----
if [ "$MAC_UPDATE_MODE" = "sparkle" ]; then
find_sign_update() {
  if [ -n "${SPARKLE_BIN:-}" ] && [ -x "$SPARKLE_BIN/sign_update" ]; then
    echo "$SPARKLE_BIN/sign_update"; return
  fi
  local c
  for c in "$HOME/Downloads/Sparkle-"*/bin/sign_update; do
    [ -x "$c" ] && { echo "$c"; return; }
  done
  return 1
}
SIGN_UPDATE="$(find_sign_update || true)"
[ -n "$SIGN_UPDATE" ] || {
  echo "未找到 Sparkle 的 sign_update。设置 SPARKLE_BIN 指向 Sparkle 发行包的 bin 目录：" >&2
  echo "  SPARKLE_BIN=~/Downloads/Sparkle-2.10.1/bin $0" >&2
  exit 1; }
fi

DMG_BASENAME="$(basename "$DMG_PATH")"
DMG_SIZE="$(stat -f %z "$DMG_PATH")"
DMG_SHA256="$(shasum -a 256 "$DMG_PATH" | awk '{print $1}')"
# v2 安装包命名：<product>-<version>-<os>-<arch>-<type>.<ext>；本地产物名不变，远端按 v2 命名
V2_DMG_NAME="mote-$VERSION-macos-arm64.dmg"
DMG_URL="$CDN_DOMAIN/$PRODUCT_DIR/$V2_DMG_NAME"
V2_ZIP_NAME="mote-$VERSION-macos-arm64.zip"
if [ "$MAC_UPDATE_MODE" = "fenestra" ]; then
  [ -f "$ZIP_PATH" ] || { echo "Fenestra app zip 不存在：$ZIP_PATH（可用 ZIP_PATH 指定）" >&2; exit 1; }
  ZIP_SIZE="$(stat -f %z "$ZIP_PATH")"
  ZIP_SHA256="$(shasum -a 256 "$ZIP_PATH" | awk '{print $1}')"
  ZIP_URL="$CDN_DOMAIN/$PRODUCT_DIR/$V2_ZIP_NAME"
fi
APPCAST_KEY="$PRODUCT_DIR/updates/$CHANNEL/appcast.xml"
APPCAST_URL="$CDN_DOMAIN/$APPCAST_KEY"
MANIFEST_KEY="$PRODUCT_DIR/updates/$CHANNEL/manifest.json"
MANIFEST_URL="$CDN_DOMAIN/$MANIFEST_KEY"
ENVELOPE_LOCAL="$REPO_ROOT/dist/manifest.sig"
ENVELOPE_KEY="$PRODUCT_DIR/updates/$CHANNEL/manifest.sig"
ENVELOPE_URL="$CDN_DOMAIN/$ENVELOPE_KEY"
PUB_DATE="$(LC_ALL=C date -u '+%a, %d %b %Y %H:%M:%S +0000')"
PUB_ISO="$(LC_ALL=C date -u '+%Y-%m-%dT%H:%M:%SZ')"

echo "===== Mote 发布 · $VERSION / $CHANNEL ====="
echo "DMG：      $DMG_PATH"
echo "远端名（v2）：$V2_DMG_NAME"
echo "大小：     $DMG_SIZE 字节"
echo "SHA256：   $DMG_SHA256"
echo "下载地址： $DMG_URL"
if [ "$MAC_UPDATE_MODE" = "fenestra" ]; then
  echo "app zip：  $ZIP_PATH"
  echo "ZIP 大小： $ZIP_SIZE 字节"
  echo "ZIP SHA256：$ZIP_SHA256"
  echo "ZIP URL：  $ZIP_URL"
else
  echo "appcast：  $APPCAST_URL"
fi
echo "manifest.json：$MANIFEST_URL"

# ---- ① 门禁：DMG 必须已公证，否则更新装上去会被 Gatekeeper 拦 ----
echo ""
echo "===== ① 校验 DMG 内 App 签名/公证"
MOUNT="$(mktemp -d -t mote-dmg)"
cleanup() { hdiutil detach "$MOUNT" >/dev/null 2>&1 || true; rm -rf "$MOUNT"; }
trap cleanup EXIT
hdiutil attach "$DMG_PATH" -mountpoint "$MOUNT" -nobrowse -readonly >/dev/null 2>&1
APP_IN_DMG="$(find "$MOUNT" -maxdepth 2 -name "*.app" | head -1)"
[ -n "$APP_IN_DMG" ] || { echo "DMG 内没有 .app" >&2; exit 1; }
SPARKLE_IN_DMG="$APP_IN_DMG/Contents/Frameworks/Sparkle.framework"
if [ "$MAC_UPDATE_MODE" = "fenestra" ]; then
  if [ -e "$SPARKLE_IN_DMG" ]; then
    echo "拒绝发布：Fenestra App 仍携带 Sparkle.framework" >&2; exit 1
  fi
  if /usr/libexec/PlistBuddy -c 'Print :SUFeedURL' "$APP_IN_DMG/Contents/Info.plist" >/dev/null 2>&1 \
     || /usr/libexec/PlistBuddy -c 'Print :SUPublicEDKey' "$APP_IN_DMG/Contents/Info.plist" >/dev/null 2>&1; then
    echo "拒绝发布：Fenestra Info.plist 仍含 SUFeedURL/SUPublicEDKey" >&2; exit 1
  fi
  APP_EXE_NAME="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' \
    "$APP_IN_DMG/Contents/Info.plist" 2>/dev/null || echo MoteFenestra)"
  APP_EXE="$APP_IN_DMG/Contents/MacOS/$APP_EXE_NAME"
  [ -x "$APP_EXE" ] || { echo "拒绝发布：$APP_EXE 不存在" >&2; exit 1; }
  python3 - "$APP_EXE" "$MANIFEST_URL" <<'PY' || {
import sys
exe, url = sys.argv[1:]
with open(exe, "rb") as f:
    if url.encode("utf-8") not in f.read():
        raise SystemExit(1)
PY
    echo "拒绝发布：Fenestra 可执行文件未包含 $MANIFEST_URL" >&2; exit 1; }
else
  # 仅旧 Mote 壳回滚：Sparkle.framework 缺失会使自动更新退化为浏览器下载。
  if [ ! -d "$SPARKLE_IN_DMG" ]; then
    echo "拒绝发布：旧壳 DMG 内 App 缺少 Sparkle.framework" >&2; exit 1
  fi
fi
APP_IN_DMG_SIZE_KB=$(du -sk "$APP_IN_DMG" | awk '{print $1}')
if [ "$APP_IN_DMG_SIZE_KB" -lt 1024 ]; then
  echo "拒绝发布：DMG 内 App 体积过小（${APP_IN_DMG_SIZE_KB} KB）" >&2
  exit 1
fi
SPCTL_OUT="$(spctl --assess --type execute -vv "$APP_IN_DMG" 2>&1 || true)"
echo "$SPCTL_OUT" | sed 's/^/  /'
echo "$SPCTL_OUT" | grep -q "Notarized Developer ID" || {
  echo "拒绝发布：DMG 内 App 未通过公证（期望 source=Notarized Developer ID）" >&2; exit 1; }
PLIST_VER="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' \
  "$APP_IN_DMG/Contents/Info.plist" 2>/dev/null || true)"
[ "$PLIST_VER" = "$VERSION" ] || echo "  警告：DMG 内版本 $PLIST_VER ≠ VERSION $VERSION"
if [ "$MAC_UPDATE_MODE" = "sparkle" ]; then
  PLIST_PUB="$(/usr/libexec/PlistBuddy -c 'Print :SUPublicEDKey' \
    "$APP_IN_DMG/Contents/Info.plist" 2>/dev/null || true)"
  [ -n "$PLIST_PUB" ] || { echo "拒绝发布：DMG 内 App 缺少 SUPublicEDKey" >&2; exit 1; }
  PLIST_FEED="$(/usr/libexec/PlistBuddy -c 'Print :SUFeedURL' \
    "$APP_IN_DMG/Contents/Info.plist" 2>/dev/null || true)"
  [ "$PLIST_FEED" = "$APPCAST_URL" ] || {
    echo "拒绝发布：DMG 内 SUFeedURL（${PLIST_FEED:-空}）与发布地址 $APPCAST_URL 不一致" >&2
    exit 1; }
  echo "  SUFeedURL 与发布地址一致：$PLIST_FEED"
fi
cleanup
trap - EXIT

if [ "$MAC_UPDATE_MODE" = "sparkle" ]; then
# ---- ② EdDSA 签名（仅 legacy Sparkle）----
echo ""
echo "===== ② EdDSA 签名"
SIG_ATTRS="$("$SIGN_UPDATE" -f "$SPARKLE_KEY" "$DMG_PATH")"
# 只取含 edSignature="..." 的那一行；忽略工具可能附带的调试行（历史事故：
# 调试行被拼进 appcast.xml，Sparkle 验签失败，应用内更新报「此更新未正确签名」）
ED_SIG="$(printf '%s\n' "$SIG_ATTRS" | sed -n 's/.*edSignature="\([^"]*\)".*/\1/p' | tail -1)"
[ -n "$ED_SIG" ] || { echo "签名失败：sign_update 输出中未找到 edSignature" >&2; exit 1; }
# Ed25519 签名固定 64 字节 → base64 固定 88 字符；不是 88 说明解析到了脏数据
case "${#ED_SIG}" in
  88) ;;
  *) echo "签名长度异常：${#ED_SIG} 字符（应为 88），拒绝继续" >&2; exit 1 ;;
esac
echo "  edSignature 长度：${#ED_SIG} 字符"

# ---- ②b 验签：edSignature 必须能被 DMG 内 SUPublicEDKey 验证 ----
# 只校验长度说明不了什么：用错私钥时长度仍是 88，客户端却会在安装时报
# 「此更新未正确签名，无法验证其真实性」（2026-11-21 的 1.0.9 即因此故障）。
echo ""
echo "===== ②b 校验 appcast 签名与包内公钥匹配"
VERIFY_DIR="$(mktemp -d)"
python3 - "$PLIST_PUB" "$VERIFY_DIR/pub.der" <<'PY'
import base64, binascii, sys
pub, out = sys.argv[1], sys.argv[2]
# Ed25519 公钥 SPKI 前缀 + 32 字节 raw key
der = binascii.unhexlify("302a300506032b6570032100" + base64.b64decode(pub).hex())
open(out, "wb").write(der)
PY
printf '%s' "$ED_SIG" | base64 -D > "$VERIFY_DIR/sig.bin"
if openssl pkeyutl -verify -pubin -inkey "$VERIFY_DIR/pub.der" -keyform DER \
     -rawin -in "$DMG_PATH" -sigfile "$VERIFY_DIR/sig.bin" >/dev/null 2>&1; then
  echo "  ✓ 签名可被包内 SUPublicEDKey 验证（Sparkle 可正常安装）"
  rm -rf "$VERIFY_DIR"
else
  echo "拒绝发布：appcast 签名无法被包内 SUPublicEDKey 验证，客户端会报「此更新未正确签名」" >&2
  echo "  appcast 必须用 sparkle_ed25519_seed 签名，不能用清单种子 ed25519_seed" >&2
  rm -rf "$VERIFY_DIR"
  exit 1
fi

# ---- ③ 生成 appcast.xml ----
echo ""
echo "===== ③ 生成 appcast.xml"
APPCAST_LOCAL="$REPO_ROOT/dist/appcast.xml"
cat > "$APPCAST_LOCAL" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<rss version="2.0" xmlns:sparkle="http://www.andymatuschak.org/xml-namespaces/sparkle">
  <channel>
    <title>Mote</title>
    <item>
      <title>Mote $VERSION</title>
      <pubDate>$PUB_DATE</pubDate>
      <sparkle:version>$BUILD</sparkle:version>
      <sparkle:shortVersionString>$VERSION</sparkle:shortVersionString>
      <sparkle:minimumSystemVersion>$MIN_OS</sparkle:minimumSystemVersion>
      <enclosure url="$DMG_URL"
                 sparkle:edSignature="$ED_SIG"
                 length="$DMG_SIZE"
                 type="application/octet-stream"/>
    </item>
  </channel>
</rss>
EOF
echo "  已生成：$APPCAST_LOCAL"
fi

# ---- ④ 生成 manifest.json（统一 Schema v2，Ed25519 签名）----
echo ""
echo "===== ④ 生成 manifest.json（v2）"
MANIFEST_LOCAL="$REPO_ROOT/dist/manifest.json"
# 另一平台段在线上：每次都先拉线上清单覆盖本地，再用 --prev 合并后整体重签。
# dist/manifest.json 是持久文件，直接拿它当 --prev 会把上一轮残留的旧平台段
# （旧版本/旧构建号）写回线上，导致另一平台「版本回退」。
if curl -fsSL "$MANIFEST_URL" -o "$MANIFEST_LOCAL.tmp" 2>/dev/null && [ -s "$MANIFEST_LOCAL.tmp" ]; then
  mv "$MANIFEST_LOCAL.tmp" "$MANIFEST_LOCAL"
else
  rm -f "$MANIFEST_LOCAL.tmp"
  echo "  警告：未能从线上获取 manifest.json，回退使用本地副本（可能含旧平台段）" >&2
fi
MANIFEST_ARGS=(
  generate
  --product "$PRODUCT_DIR"
  --channel "$CHANNEL"
  --platform macos
  --version "$VERSION"
  --build "$BUILD"
  --min-os "$MIN_OS"
  --artifact "dmg=$DMG_PATH"
  --key "$SIGN_KEY"
  --out "$MANIFEST_LOCAL"
)
if [ "$MAC_UPDATE_MODE" = "fenestra" ]; then
  MANIFEST_ARGS+=(--artifact "zip=$ZIP_PATH")
fi
[ -n "$NOTES_URL" ] && MANIFEST_ARGS+=(--notes-url "$NOTES_URL")
MANIFEST_ARGS+=(--rollout "$ROLLOUT_PERCENT")
if [ "$MANDATORY_ON" = "1" ]; then
  MANIFEST_ARGS+=(--mandatory --mandatory-reason "$MANDATORY_REASON")
  [ -n "$MANDATORY_DEADLINE" ] && MANIFEST_ARGS+=(--mandatory-deadline "$MANDATORY_DEADLINE")
fi
[ -s "$MANIFEST_LOCAL" ] && MANIFEST_ARGS+=(--prev "$MANIFEST_LOCAL")
python3 "$REPO_ROOT/tools/release/manifest_v2.py" "${MANIFEST_ARGS[@]}"

echo "  已生成：$MANIFEST_LOCAL"
[ -n "$NOTES_URL" ] && echo "  notes_url: $NOTES_URL" || echo "  notes_url: (未设置)"
PUB_HEX="$(python3 "$REPO_ROOT/tools/release/manifest_v2.py" pubkey --key "$SIGN_KEY" | sed 's/.*：//')"

# Mote 双格式：旧客户端继续读 manifest.json；新客户端优先读 manifest.sig。
# payload 与旧 v2 canonical bytes 完全一致，因此复用同一签名，无需再次签名。
python3 "$REPO_ROOT/tools/release/manifest_envelope.py" generate \
  --manifest "$MANIFEST_LOCAL" --out "$ENVELOPE_LOCAL" --key "$SIGN_KEY"

# ---- ⑤ 上传 OSS ----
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

# ---- ④b 发布门禁（三仓库共用 tools/release/guard.py，v2 规则）----
GUARD_PY="${GUARD_PY:-$REPO_ROOT/tools/release/guard.py}"
GUARD_ARGS=(
  --product "$PRODUCT_DIR" --kind mac --channel "$CHANNEL"
  --file "$DMG_PATH" --name "$V2_DMG_NAME"
  --manifest "$MANIFEST_LOCAL" --pub-hex "$PUB_HEX"
  --mac-update "$MAC_UPDATE_MODE"
# 注：guard.py 已移除 --schema 参数（argparse 无此选项），强制 v2
)
if [ "$MAC_UPDATE_MODE" = "fenestra" ]; then
  GUARD_ARGS+=(--zip "$ZIP_PATH" --zip-name "$V2_ZIP_NAME")
fi
[ "$SKIP_UPLOAD" = "true" ] && GUARD_ARGS+=(--offline)
# 漂移放行只在这一处注入：preflight 与 verify-live 共用 GUARD_ARGS，
# 漏一处就会出现「产物已上传、verify-live 才炸」的半发布。
if [ -n "$HOTFIX_REASON" ]; then
  GUARD_ARGS+=(--allow-build-drift)
  echo "HOTFIX 显式放行：product=$PRODUCT_DIR platform=mac version=$VERSION build=$BUILD reason=$HOTFIX_REASON"
fi
echo ""
echo "===== ④b 发布门禁"
python3 "$GUARD_PY" preflight "${GUARD_ARGS[@]}"

if [ "$SKIP_UPLOAD" = "true" ]; then
  echo ""
  echo "===== ⑤ [SKIP_UPLOAD] 跳过上传"
else
  echo ""
  echo "===== ⑤ 上传"
  [ -f "$OSS_ENV_FILE" ] || { echo "缺少 OSS 凭据文件：${OSS_ENV_FILE}（或用环境变量传入）" >&2; exit 1; }
  # shellcheck disable=SC1090
  set -a; . "$OSS_ENV_FILE"; set +a
  for v in OSS_ACCESS_KEY_ID OSS_ACCESS_KEY_SECRET OSS_BUCKET OSS_REGION; do
    eval "[ -n \"\${$v:-}\" ]" || { echo "缺少环境变量 $v" >&2; exit 1; }
  done
  OSS_PY="${OSS_PY:-$HOME/.venv-oss/bin/python}"
  [ -x "$OSS_PY" ] || { echo "缺少 oss2 环境：$OSS_PY" >&2; exit 1; }
  oss_upload "$DMG_PATH" "$PRODUCT_DIR/$V2_DMG_NAME" \
    "public, max-age=31536000, immutable" "application/octet-stream"
  if [ "$MAC_UPDATE_MODE" = "fenestra" ]; then
    oss_upload "$ZIP_PATH" "$PRODUCT_DIR/$V2_ZIP_NAME" \
      "public, max-age=31536000, immutable" "application/zip"
  else
    oss_upload "$APPCAST_LOCAL" "$APPCAST_KEY" \
      "no-cache, max-age=60" "application/rss+xml"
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

# ---- ⑥ 线上校验 ----
echo ""
echo "===== ⑥ 线上校验"
if [ "$SKIP_UPLOAD" = "true" ]; then
  if [ "$MAC_UPDATE_MODE" = "sparkle" ]; then
    echo "  （跳过）本地 appcast：$APPCAST_LOCAL"
  else
    echo "  （跳过）本地 app zip：$ZIP_PATH"
  fi
  echo "  （跳过）本地清单：$MANIFEST_LOCAL"
  echo "  （跳过）本地信封：$ENVELOPE_LOCAL"
  python3 "$REPO_ROOT/tools/release/manifest_envelope.py" verify \
    --envelope "$ENVELOPE_LOCAL" --manifest "$MANIFEST_LOCAL" --key "$SIGN_KEY"
else
  if [ "$MAC_UPDATE_MODE" = "sparkle" ]; then
    CODE="$(curl -s -o /tmp/mote-appcast-check.xml -w '%{http_code}' "$APPCAST_URL")"
    echo "  GET $APPCAST_URL → HTTP $CODE"
    [ "$CODE" = "200" ] && grep -q "edSignature" /tmp/mote-appcast-check.xml \
      && echo "  ✓ 线上 appcast 含 edSignature" \
      || echo "  ✗ 线上 appcast 异常，请检查上传结果（OSS 直连无 CDN，源站即时生效）"
    rm -f /tmp/mote-appcast-check.xml
  else
    CODE="$(curl -sI -o /dev/null -w '%{http_code}' "$ZIP_URL")"
    echo "  HEAD $ZIP_URL → HTTP $CODE"
    [ "$CODE" = "200" ] \
      || echo "  ✗ 线上 app zip 不可访问（清单已发布，需立即修复或回滚清单）"
  fi

  CODE="$(curl -s -o /tmp/mote-manifest-check.json -w '%{http_code}' "$MANIFEST_URL")"
  echo "  GET $MANIFEST_URL → HTTP $CODE"
  MANIFEST_HASH_OK=true
  grep -q "\"version\":[[:space:]]*\"$VERSION\"" /tmp/mote-manifest-check.json || MANIFEST_HASH_OK=false
  grep -q "\"sha256\":[[:space:]]*\"$DMG_SHA256\"" /tmp/mote-manifest-check.json || MANIFEST_HASH_OK=false
  if [ "$MAC_UPDATE_MODE" = "fenestra" ]; then
    grep -q "\"sha256\":[[:space:]]*\"$ZIP_SHA256\"" /tmp/mote-manifest-check.json || MANIFEST_HASH_OK=false
  fi
  if [ "$CODE" = "200" ] && [ "$MANIFEST_HASH_OK" = "true" ]; then
    echo "  ✓ 线上 manifest.json 版本与全部已发布产物 SHA256 一致"
  else
    echo "  ✗ 线上 manifest.json 异常，请检查上传结果（OSS 直连无 CDN，源站即时生效）"
  fi
  rm -f /tmp/mote-manifest-check.json

  CODE="$(curl -s -o /tmp/mote-manifest-check.sig -w '%{http_code}' "$ENVELOPE_URL")"
  echo "  GET $ENVELOPE_URL → HTTP $CODE"
  if [ "$CODE" != "200" ]; then
    echo "  ✗ 线上 manifest.sig 不可访问；发布判失败，请按回滚 Runbook 立即补齐双清单" >&2
    rm -f /tmp/mote-manifest-check.sig /tmp/mote-manifest-check.json
    exit 1
  fi
  if ! curl -fsS "$MANIFEST_URL" -o /tmp/mote-manifest-check.json; then
    echo "  ✗ 无法重新下载线上 manifest.json，不能完成双格式一致性校验" >&2
    rm -f /tmp/mote-manifest-check.sig /tmp/mote-manifest-check.json
    exit 1
  fi
  if ! python3 "$REPO_ROOT/tools/release/manifest_envelope.py" verify \
      --envelope /tmp/mote-manifest-check.sig \
      --manifest /tmp/mote-manifest-check.json --key "$SIGN_KEY"; then
    echo "  ✗ 线上 manifest.sig 签名或双格式一致性异常；发布判失败，请按回滚 Runbook 修复" >&2
    rm -f /tmp/mote-manifest-check.sig /tmp/mote-manifest-check.json
    exit 1
  fi
  echo "  ✓ 线上 manifest.sig 签名及与 manifest.json 的一致性通过"
  rm -f /tmp/mote-manifest-check.sig /tmp/mote-manifest-check.json

  if [ -n "$NOTES_URL" ]; then
    CODE="$(curl -s -o /dev/null -w '%{http_code}' -I "$NOTES_URL")"
    echo "  GET $NOTES_URL → HTTP $CODE"
    [ "$CODE" = "200" ] && echo "  ✓ 线上发布说明可访问" \
      || echo "  ✗ 线上发布说明不可访问，请检查上传结果"
  fi
  echo "  -- 统一门禁 verify-live --"
  python3 "$GUARD_PY" verify-live "${GUARD_ARGS[@]}"
fi

# ---- ⑦ docs 自检：包体实测 + 实现状态巡检 ----
# 教训：设计文档会随时间漂移——包体数值偏离实际、实现状态写着「未实现」但代码早已完成。
echo ""
echo "===== ⑦ docs 自检（包体实测 + 实现状态）"
DOCS_ROOT="$REPO_ROOT/docs"
if [ -d "$DOCS_ROOT" ]; then
  DMG_SIZE=$(stat -f%z "$DMG_PATH" 2>/dev/null || stat -c%s "$DMG_PATH" 2>/dev/null || echo "?")
  DMG_MIB=$(python3 -c "print(f'{int($DMG_SIZE)/1024/1024:.2f}')" 2>/dev/null || echo "?")
  TODAY=$(date '+%Y-%m-%d')
  echo "  📦 包体实测（版本 $VERSION / ${TODAY}）"
  echo "     DMG: ${DMG_SIZE}B (${DMG_MIB} MiB)"

  WATCH_WORDS="未实现|待补|待处理|TODO|FIXME|缺口|缺失|尚未|计划实现"
  HITS=$(grep -rnE "$WATCH_WORDS" "$DOCS_ROOT" --include="*.md" -l 2>/dev/null || true)
  if [ -n "$HITS" ]; then
    echo ""
    echo "  🔍 实现状态巡检（docs/ 中含「未实现/待补/TODO」等字样）"
    while IFS= read -r f; do
      [ -z "$f" ] && continue
      COUNT=$(grep -cE "$WATCH_WORDS" "$f" 2>/dev/null || echo 0)
      REL="${f#$REPO_ROOT/}"
      echo "     $REL ($COUNT 处)"
      grep -nE "$WATCH_WORDS" "$f" 2>/dev/null | head -2 | sed 's/^/       L/'
    done <<< "$HITS"
    echo ""
    echo "     → 发布前核对这些条目的代码现状；已实现的及时改掉。"
  else
    echo ""
    echo "  🔍 实现状态巡检：docs/ 未发现待补标记 ✓"
  fi
fi

echo ""
echo "================ 完成 ================"
echo "版本：      $VERSION"
GIT_HASH="$(git rev-parse --short HEAD 2>/dev/null || echo "unknown")"
echo "commit：    $GIT_HASH"
echo "DMG：       $DMG_URL"
echo "SHA256：    $DMG_SHA256"
if [ "$MAC_UPDATE_MODE" = "fenestra" ]; then
  echo "app zip：   $ZIP_URL"
  echo "ZIP SHA256：$ZIP_SHA256"
else
  echo "appcast：   $APPCAST_URL"
fi
echo "manifest.json：$MANIFEST_URL"
