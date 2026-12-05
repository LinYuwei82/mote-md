#!/usr/bin/env bash
# publish_macos.sh 的可复用阶段函数。由入口在设置 REPO_ROOT 后 source；
# 所有变量仍在同一 shell 中共享，保持原有发布顺序与失败语义。

# ① 挂载 DMG，校验 App 结构、壳形态、公证与 Sparkle 配置。
publish_macos_verify_dmg() {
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
}

# ②/③ 仅 legacy Sparkle：签名、用包内公钥验签并生成 appcast.xml。
publish_macos_sign_appcast() {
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
}

# ⑦ docs 自检：包体实测 + 实现状态巡检。只提示，不改变发布结果。
publish_macos_docs_check() {
  echo ""
  echo "===== ⑦ docs 自检（包体实测 + 实现状态）"
  DOCS_ROOT="$REPO_ROOT/docs"
  [ -d "$DOCS_ROOT" ] || return 0
  DMG_SIZE=$(stat -f%z "$DMG_PATH" 2>/dev/null || stat -c%s "$DMG_PATH" 2>/dev/null || echo "?")
  DMG_MIB=$(python3 -c "print(f'{int($DMG_SIZE)/1024/1024:.2f}')" 2>/dev/null || echo "?")
  TODAY=$(date '+%Y-%m-%d')
  echo "  📦 包体实测（版本 $VERSION / ${TODAY}）"
  echo "     DMG: ${DMG_SIZE}B (${DMG_MIB} MiB)"

  WATCH_WORDS="未实现|待补|待处理|TODO|FIXME|缺口|缺失|尚未|计划实现"
  HITS=$(grep -rnE "$WATCH_WORDS" "$DOCS_ROOT" --include="*.md" -l 2>/dev/null || true)
  if [ -z "$HITS" ]; then
    echo ""
    echo "  🔍 实现状态巡检：docs/ 未发现待补标记 ✓"
    return 0
  fi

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
}
