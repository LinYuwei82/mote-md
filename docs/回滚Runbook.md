# 紧急回滚 Runbook

适用于三个产品：Mote / 小兔 / DevCard。

**前提：** 发布前 `guard.py doctor --product <x> --platform both` 全部就绪；发布机本地保留至少一份可回退版本的清单和产物（推荐在 `dist/rollback/<版本>/` 下归档）。

**签名密钥位置**（三家不同，注意用对）：

| 产品 | Ed25519 签名种子 | Sparkle 签名私钥 |
|---|---|---|
| Mote | `~/.config/mote-updates/ed25519_seed.b64`（`SIGN_KEY`，当前 Fenestra 必需） | 仅旧壳回滚：`~/.config/mote-updates/sparkle_ed25519_seed.b64`（`SPARKLE_KEY`，对应旧包 `SUPublicEDKey`）；Fenestra 不读取该 key |
| 小兔 | `~/.config/xiaotu-updates/update_signing_2026.pem` | 无（iOS 自研） |
| DevCard | `~/.config/devcard/manifest-keys/ed25519_seed.b64` | `~/.config/devcard/sparkle-keys/private_key.pem` |

---

## 场景一：清单签名/字段错误（安装包本身没问题）

**症状：** 客户端报"清单验签失败"、或者某个平台段的 `notes_url` 写错。

**核心工具：** `manifest_v2.py resign` — **不重新打包**，只改字段并整体重签。

### 1a. 只改 notes_url

```bash
PRODUCT=mote
PRODUCT_DIR=mote   # OSS 桶内子目录
KEY=~/.config/mote-updates/ed25519_seed.b64

# ① 取线上清单
curl -fsSL https://dl.xiaotu.online/$PRODUCT_DIR/updates/stable/manifest.json \
  -o /tmp/manifest-live.json

# ② 改 notes_url（resign 只重签，刷新 updated_at；默认同时写 macos / windows 两段）
python3 tools/release/manifest_v2.py resign --manifest /tmp/manifest-live.json \
  --key $KEY \
  --notes-url https://dl.xiaotu.online/$PRODUCT_DIR/release-notes-1.0.4.html

# ③ 自验签
python3 tools/release/manifest_v2.py verify --manifest /tmp/manifest-live.json \
  --key "$KEY"

# ③b 仅 Mote：由重签后的同一正文重新生成信封并交叉验证。
#     小兔 / DevCard 跳过本步及下方所有 manifest.sig 步骤。
python3 tools/release/manifest_envelope.py generate \
  --manifest /tmp/manifest-live.json --out /tmp/manifest-live.sig --key $KEY

# ④ 上传覆盖（OSS 直连，上传即生效）。Mote 必须同时上传两个对象；
#    两个对象不是原子切换，操作要连续完成并立即做 ⑤。
ossutil -c ~/.config/xiaotu-updates/.env cp /tmp/manifest-live.json \
  oss://xiaotu-update-sz/$PRODUCT_DIR/updates/stable/manifest.json \
  -f
ossutil -c ~/.config/xiaotu-updates/.env cp /tmp/manifest-live.sig \
  oss://xiaotu-update-sz/$PRODUCT_DIR/updates/stable/manifest.sig -f
# .sig 也应设置 Cache-Control: no-cache, max-age=60、Content-Type: application/json；
# 若你的 ossutil 版本使用 meta 参数而非 headers，请按本机 ossutil 帮助设置。

# ⑤ 线上校验
curl -fsSL https://dl.xiaotu.online/$PRODUCT_DIR/updates/stable/manifest.json \
  -o /tmp/manifest-after.json
python3 tools/release/manifest_v2.py verify --manifest /tmp/manifest-after.json \
  --key "$KEY"
# 仅 Mote：同时下载并验证信封与旧清单一致。
curl -fsSL https://dl.xiaotu.online/$PRODUCT_DIR/updates/stable/manifest.sig \
  -o /tmp/manifest-after.sig
python3 tools/release/manifest_envelope.py verify \
  --envelope /tmp/manifest-after.sig --manifest /tmp/manifest-after.json --key $KEY
```

> **Mote 双写窗口**：OSS 的两个对象不是原子切换。先覆盖 `manifest.json`、后覆盖 `manifest.sig` 时，新版可能短暂继续执行旧信封策略，旧客户端/下载页则可能提前看到新 JSON；反过来先传 sig 亦然。每份响应都能独立通过签名验证，因此不会仅因双写顺序触发验签失败，但灰度/强更状态可能短暂不一致。紧急操作应尽快连续上传两个对象，并在 ⑤ 做双对象一致性校验。

### 1b. 改 rollout_percent（灰度放量）

```bash
python3 tools/release/manifest_v2.py resign --manifest /tmp/manifest-live.json \
  --key $KEY --rollout 60
# 同上步骤 ③④⑤；Mote 必须从更新后的 /tmp/manifest-live.json 重新生成 .sig
```

### 1c. 撤回强制更新（mandatory）

误发强制更新、或想从强制退回正常提示时，用 `--clear-mandatory` 移除
`mandatory` / `mandatory_reason` / `mandatory_deadline` 三字段后整体重签
（版本、产物、`rollout_percent` 均不变）：

```bash
python3 tools/release/manifest_v2.py resign --manifest /tmp/manifest-live.json \
  --key $KEY --clear-mandatory
# 同上步骤 ③④⑤；Mote 必须从撤回强更后的 JSON 重新生成 .sig 并双上传
```

撤回后客户端下次检查按普通更新处理（可「稍后」）；已升级的客户端不受影响。
如需同时暂停灰度，可再加 `--rollout 1`。

### 1d. 换签名密钥

```bash
# 仅 Mote：rekey 同时更新 key_id、刷新 updated_at、用新私钥重签并生成 .sig；
# 不改变版本、产物、灰度或强更字段。
# 先确认新 key_id 与新公钥已加入将接收此次更新的客户端 keyring/信任常量。
python3 tools/release/manifest_envelope.py rekey \
  --manifest /tmp/manifest-live.json \
  --key ~/.config/mote-updates/ed25519_seed_NEW.b64 \
  --key-id 2026-12
# 随后执行 ④ 双上传、⑤ 双格式线上验证（⑤ 的 --key 也必须改用新私钥）。
```

小兔 / DevCard 换钥仍使用各自的 `manifest_v2.py` 流程，并需显式确认/修改清单 `key_id` 与客户端信任列表；不要直接套用上面的 Mote 专用 `rekey`。

**注意：** 普通 `resign` 会拒绝未签名的清单，且必须带 `--rollout` / `--notes-url` / `--clear-mandatory` 之一；它不是换钥命令。如果线上清单还没签过，用 `manifest_v2.py generate --prev <path>` 从产物重新生成并整体签。

---

## 场景二：安装包残缺 / 有 bug（清单没问题，但产物本身有问题）

**症状：** 下载后的 DMG 打不开、EXE 被杀毒误报、旧壳 Sparkle.framework 不在位（见 mote 1.0.4），或 Fenestra zip 顶层不是唯一的 `MoteFenestra.app`。

**判断：** 同版本重发（修复产物内容）vs 升版本号（正常发版）

### 2a. 覆盖同名包（immutable 缓存下的快速修复）

OSS 对象标记 `immutable, max-age=31536000`，**同名重传会替换源站**。客户端可能命中浏览器/系统缓存，**仅限紧急修复**，之后必须升版本号发正式版。同版本重发必须递增 `build`（本项目根 `BUILD.txt` 与 tag 里的 build 同步递增），否则客户端不会再次提示。

```bash
# ① 重新打包（正常流程，略；版本号取自 VERSION.txt）
# ② 用 publish_macos.sh / publish_windows.sh 按同版本号重发；不传 BUILD 时脚本读本项目根 BUILD.txt
bash tools/release/publish_macos.sh
# 或（Windows）
bash tools/release/publish_windows.sh

# ③ 线上 SHA256 必须变化（guard verify-live 会校验；Fenestra 同时验 dmg + app zip）
python3 tools/release/guard.py verify-live \
  --product mote --kind mac --mac-update fenestra \
  --file dist/Mote-Fenestra-macOS-native-<版本>.dmg \
  --zip dist/Mote-Fenestra-macOS-native-<版本>.zip \
  --name mote-<版本>-macos-arm64.dmg --zip-name mote-<版本>-macos-arm64.zip
# 旧壳回滚则去掉 --mac-update fenestra，并改用 dist/Mote-macOS-native-<版本>.dmg
```

### 2b. 升版本号（推荐）

按正常发布流程走，直接跳转到下一个 patch 号（如 1.0.4 → 1.0.5）。无需任何回滚操作。

---

## 场景三：整版本回退（最新版本有严重问题，回退到上一个已知好版本）

**前提：** 桶内保留着上一版本的安装包和本地签名过的清单副本（见 OSS-发布布局.md 3.1-3.3 节）。

```bash
PRODUCT=mote
PRODUCT_DIR=mote
KEY=~/.config/mote-updates/ed25519_seed.b64

# ① 找到上一版本清单（本地 dist/rollback/ 归档，或从旧 tag 恢复）
cp dist/rollback/1.0.3/manifest.json /tmp/manifest-rollback.json

# ② 重签（刷新 updated_at；字段内容与当时签名时保持一致）
python3 tools/release/manifest_v2.py resign --manifest /tmp/manifest-rollback.json \
  --key $KEY

# ③ 可选：替换 notes_url 指向"紧急回退说明页"
python3 tools/release/manifest_v2.py resign --manifest /tmp/manifest-rollback.json \
  --key $KEY \
  --notes-url https://dl.xiaotu.online/$PRODUCT_DIR/release-notes-rollback.html

# ④ 自验签 + 上传（同场景一的步骤 ③④）
# ④b 仅 Mote：从回滚 JSON 重新生成信封，两个对象都要上传。
python3 tools/release/manifest_envelope.py generate \
  --manifest /tmp/manifest-rollback.json --out /tmp/manifest-rollback.sig --key $KEY
ossutil -c ~/.config/xiaotu-updates/.env cp /tmp/manifest-rollback.json \
  oss://xiaotu-update-sz/$PRODUCT_DIR/updates/stable/manifest.json -f
ossutil -c ~/.config/xiaotu-updates/.env cp /tmp/manifest-rollback.sig \
  oss://xiaotu-update-sz/$PRODUCT_DIR/updates/stable/manifest.sig -f

# ⑤ 线上校验：两个清单都验证；客户端会从清单看到 platform.version 下降。
#    注意：现有版本比较会把“版本下降”视为已是最新，并非强制降级安装；
#    真正撤回问题版本还需暂停灰度/撤下产物并提供手动下载。
```

**回滚后必须做：**
- 仓库 `docs/release-notes-<新版本号>.html` 写清楚"紧急回滚到 vX.Y.Z"的原因和已知限制
- 通知用户 / 企业管理员暂缓自动更新到有问题的版本

---

## 场景四：旧壳 appcast.xml 需要紧急重签（仅 macOS Sparkle 回滚）

当前 Fenestra 发布链不生成/上传 appcast，也不登记 Appcast 公钥；此场景只影响仍在使用
旧 `Mote.app` 的用户。Fenestra 清单回滚只需恢复已签名 manifest 及真实可下载的
DMG/zip，不要把 appcast 当作必需步骤。若同时为旧壳回滚发布，则 appcast 必须同步，
否则旧客户端可能卡在旧 feed。

```bash
PRODUCT=mote
KEY=~/.config/mote-updates/ed25519_seed.b64                    # 清单 v2 签名种子
SPARKLE_KEY=~/.config/mote-updates/sparkle_ed25519_seed.b64    # appcast 签名（对应包内 SUPublicEDKey）
SPARKLE_BIN=~/.config/mote-updates/bin  # 或下载的 Sparkle 发行包 bin

# 仅旧壳回滚：显式 sparkle 模式重跑发布脚本，生成并上传 appcast + manifest
MAC_UPDATE_MODE=sparkle bash tools/release/publish_macos.sh

# 手工重签：sign_update 的对象是 DMG，不是 appcast.xml
#   1) 取线上 appcast
curl -fsSL https://dl.xiaotu.online/$PRODUCT_DIR/updates/stable/appcast.xml \
  -o /tmp/appcast-live.xml
#   2) 对 DMG 取签名：$SPARKLE_BIN/sign_update dist/Mote-macOS-native-<版本>.dmg -f $SPARKLE_KEY
#   3) 把输出的 sparkle:edSignature / length 填进 /tmp/appcast-live.xml 对应 <enclosure>
#   4) 上传 appcast.xml（Cache-Control: public, max-age=60）
ossutil -c ~/.config/xiaotu-updates/.env cp /tmp/appcast-live.xml \
  oss://xiaotu-update-sz/$PRODUCT_DIR/updates/stable/appcast.xml \
  -f --headers "Cache-Control:public, max-age=60"
```

---

## 快速决策树

```
线上问题
├── 客户端验签失败 / notes_url 错 → 场景一 resign
├── 安装包有 bug / 残缺
│   ├── 要快速救场、1 小时内 → 场景 2a 覆盖同名
│   └── 能等下一轮正常发版 → 场景 2b 升版本号
├── 最新版本严重问题 → 场景三 回退清单到上一好版本
└── 旧 macOS 壳 Sparkle appcast 问题 → 场景四（Fenestra 不需要）

任何场景完成后必做：
  guard.py verify-live --product X --kind mac/win --file ...
  线上 curl 取清单 + manifest_v2.py verify 自验签
```

## 风险清单

| 风险 | 规避 |
|---|---|
| resign 时用错密钥 → 客户端验签失败 | resign 之后必须 `verify --key <私钥>` 自验签 |
| OSS 上传同名包 immutable 缓存导致客户端仍用旧字节 | 紧急修复后 24 小时内必须升版本号发正式版 |
| 回退版本的安装包已从桶清理 | 发布脚本禁止删除上一版本；清理前必须确认有本地归档 |
| resign 覆盖另一平台刚写入的段（并发竞态） | 取线上清单后快速操作；或 `--platform mac` 只改单个平台 |
