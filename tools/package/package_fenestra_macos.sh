#!/bin/bash
# Fenestra 外壳 macOS 发布包：构建 MoteFenestra.app → Developer ID 签名 → 公证 → DMG + app zip。
# 与 package_macos.sh 分开：旧壳产物是 Mote.app，新壳是 MoteFenestra.app，避免互相覆盖。
# zip 顶层只含 MoteFenestra.app，供 Fenestra make_app_bundle_strategy 解包交换；
# DMG 供手动下载与一次性迁移。两者必须来自同一次签名构建，分别记录 SHA256/大小。
#
# 用法：
#   MOTE_FENESTRA_ROOT=/path/to/fenestra bash tools/package/package_fenestra_macos.sh
# 输出：dist/Mote-Fenestra-macOS-native-<版本>.dmg
#       dist/Mote-Fenestra-macOS-native-<版本>.zip
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
FENESTRA_ROOT="${MOTE_FENESTRA_ROOT:-$ROOT/../fenestra}"
BUILD_DIR="$ROOT/build/fenestra-release"
DIST_DIR="$ROOT/dist"
APP_NAME="MoteFenestra"
PKG_NAME="Mote-Fenestra-macOS-native"
SIGN_IDENTITY="$(security find-identity -v -p codesigning 2>&1 \
    | sed -n 's/.*"Developer ID Application: \(.*\)".*/\1/p' | head -1)"
NOTARY_PROFILE="${MOTE_NOTARY_PROFILE:-mote-notary}"

[ -n "$SIGN_IDENTITY" ] || { echo "缺少 Developer ID Application 证书" >&2; exit 1; }
[ -f "$FENESTRA_ROOT/CMakeLists.txt" ] || {
    echo "找不到 Fenestra 仓库：$FENESTRA_ROOT" >&2; exit 1; }
if xcrun notarytool history --keychain-profile "$NOTARY_PROFILE" 2>&1 \
    | head -1 | grep -qi error; then
    echo "缺少 notarytool profile：$NOTARY_PROFILE" >&2
    exit 1
fi

VERSION="$(tr -d '[:space:]' < "$ROOT/VERSION.txt")"
BUILD_NUMBER="$(tr -d '[:space:]' < "$ROOT/BUILD.txt")"
case "$BUILD_NUMBER" in *[!0-9]*|"") echo "BUILD.txt 必须是纯数字" >&2; exit 1 ;; esac

echo "==> 配置并构建 ${APP_NAME}（Fenestra: ${FENESTRA_ROOT}）"
# zstd 关闭：避免把 /opt/homebrew 的 libzstd 带进发布包。
cmake -S "$ROOT/native" -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DMOTE_FENESTRA_SHELL=ON \
    -DMOTE_FENESTRA_ROOT="$FENESTRA_ROOT" \
    -DFENESTRA_ENABLE_ZSTD=OFF \
    -DMOTE_RELEASE_BUILD=ON \
    -DMOTE_BUILD="$BUILD_NUMBER"
cmake --build "$BUILD_DIR" --target "$APP_NAME" -j"$(sysctl -n hw.ncpu)"

APP_PATH="$BUILD_DIR/$APP_NAME.app"
[ -d "$APP_PATH" ] || { echo "未生成 $APP_PATH" >&2; exit 1; }
APP_VERSION="$(plutil -extract CFBundleShortVersionString raw "$APP_PATH/Contents/Info.plist")"
[ "$APP_VERSION" = "$VERSION" ] || {
    echo "产物版本 $APP_VERSION ≠ VERSION.txt $VERSION" >&2; exit 1; }
plutil -extract CFBundleDocumentTypes xml1 -o - "$APP_PATH/Contents/Info.plist" >/dev/null || {
    echo "Info.plist 缺少 CFBundleDocumentTypes（.md 关联）" >&2; exit 1; }

STAGE="${TMPDIR:-/tmp}/mote-fenestra-package"
rm -rf "$STAGE" && mkdir -p "$STAGE/dmg"
ditto "$APP_PATH" "$STAGE/app/$APP_NAME.app"
APP_STAGE="$STAGE/app/$APP_NAME.app"
find "$APP_STAGE" -name '.DS_Store' -delete
xattr -cr "$APP_STAGE"
strip -x "$APP_STAGE/Contents/MacOS/$APP_NAME" 2>/dev/null || true

# ---- 产物完整性门禁：Fenestra 壳不得携带 Sparkle ----
# 清理旧增量构建可能遗留的 framework；CMake POST_BUILD 也会清理，这里对暂存包再兜底。
SPARKLE_FW="$APP_STAGE/Contents/Frameworks/Sparkle.framework"
rm -rf "$SPARKLE_FW"
if [ -e "$SPARKLE_FW" ]; then
    echo "拒绝打包：无法移除 $SPARKLE_FW" >&2
    exit 1
fi
if otool -L "$APP_STAGE/Contents/MacOS/$APP_NAME" | grep -q 'Sparkle.framework'; then
    echo "拒绝打包：可执行文件仍链接 Sparkle.framework" >&2
    exit 1
fi
if plutil -extract SUFeedURL raw "$APP_STAGE/Contents/Info.plist" >/dev/null 2>&1 \
    || plutil -extract SUPublicEDKey raw "$APP_STAGE/Contents/Info.plist" >/dev/null 2>&1; then
    echo "拒绝打包：Fenestra Info.plist 仍含 Sparkle 更新键" >&2
    exit 1
fi
APP_SIZE_KB=$(du -sk "$APP_STAGE" | awk '{print $1}')
if [ "$APP_SIZE_KB" -lt 1024 ]; then
    echo "拒绝打包：.app 体积过小（${APP_SIZE_KB} KB，应 > 1024 KB）" >&2
    exit 1
fi

echo "==> 签名 $SIGN_IDENTITY"
SIGN_NAME="Developer ID Application: $SIGN_IDENTITY"
codesign --force --sign "$SIGN_NAME" \
    --options runtime --timestamp \
    --entitlements "$ROOT/packaging/entitlements.plist" "$APP_STAGE"
codesign --verify --deep --strict "$APP_STAGE"
if otool -L "$APP_STAGE/Contents/MacOS/$APP_NAME" | grep -E '/opt/homebrew|/usr/local'; then
    echo "发布包仍依赖开发机绝对路径" >&2; exit 1
fi

echo "==> 生成并签名 DMG"
ditto "$APP_STAGE" "$STAGE/dmg/$APP_NAME.app"
ln -s /Applications "$STAGE/dmg/Applications"
DMG="$STAGE/$PKG_NAME-$APP_VERSION.dmg"
hdiutil create -volname "MoteFenestra" -srcfolder "$STAGE/dmg" \
    -ov -format UDZO -fs HFS+ "$DMG" >/dev/null
hdiutil verify "$DMG" >/dev/null
codesign --force --sign "Developer ID Application: $SIGN_IDENTITY" --timestamp "$DMG"

echo "==> 公证（${NOTARY_PROFILE}）"
xcrun notarytool submit "$DMG" --keychain-profile "$NOTARY_PROFILE" \
    --wait --timeout 900 2>&1 | tee "$STAGE/notary.log" | tail -8
tr '\r' '\n' < "$STAGE/notary.log" | grep -q 'status: Accepted' || {
    echo "公证未通过，查看 $STAGE/notary.log" >&2; exit 1; }

xcrun stapler staple "$DMG"
xcrun stapler validate "$DMG"
# 同一 .app 已随 DMG 公证；把票据也 stapling 到 app，再生成自动更新 zip。
# 注意：必须在 stapling 后计算 zip 的 SHA256/size，不能复用签名前或 DMG 的摘要。
xcrun stapler staple "$APP_STAGE"
xcrun stapler validate "$APP_STAGE"
ZIP="$STAGE/$PKG_NAME-$APP_VERSION.zip"
ditto -c -k --keepParent "$APP_STAGE" "$ZIP"
unzip -t "$ZIP" >/dev/null

MNT="$STAGE/mnt"; mkdir -p "$MNT"
hdiutil attach "$DMG" -nobrowse -mountpoint "$MNT" >/dev/null
spctl --assess --type execute -vv "$MNT/$APP_NAME.app" 2>&1 | grep -q accepted || {
    echo "DMG 内 app 未通过 spctl" >&2; hdiutil detach "$MNT" >/dev/null || true; exit 1; }
hdiutil detach "$MNT" >/dev/null

mkdir -p "$DIST_DIR"
cp "$DMG" "$DIST_DIR/"
cp "$ZIP" "$DIST_DIR/"
echo "DMG：$DIST_DIR/$PKG_NAME-$APP_VERSION.dmg"
stat -f "DMG 字节数：%z" "$DIST_DIR/$PKG_NAME-$APP_VERSION.dmg"
echo "ZIP：$DIST_DIR/$PKG_NAME-$APP_VERSION.zip"
stat -f "ZIP 字节数：%z" "$DIST_DIR/$PKG_NAME-$APP_VERSION.zip"
shasum -a 256 "$DIST_DIR/$PKG_NAME-$APP_VERSION.dmg" "$DIST_DIR/$PKG_NAME-$APP_VERSION.zip"
