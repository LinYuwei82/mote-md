#!/usr/bin/env python3
"""Mote 专用：v2 manifest.json 与独立 manifest.sig 信封互转/校验。

信封格式（与 Fenestra updater 对齐）：
    {
      "payload": base64(canonical v2 body without top-level signature),
      "signature": base64(64-byte Ed25519 signature over decoded payload),
      "key_id": "2026-11"
    }

Mote v2 的旧签名本来就覆盖同一份 canonical bytes，因此转换不需要私钥：
manifest.json 的 signature 可直接复用到信封。本工具不修改三产品共享的
manifest_v2.py；只复用其序列化、Ed25519 与公钥读取函数。

常用：
  python3 tools/release/manifest_envelope.py generate \
    --manifest dist/manifest.json --out dist/manifest.sig
  python3 tools/release/manifest_envelope.py verify \
    --envelope dist/manifest.sig --manifest dist/manifest.json \
    --key ~/.config/mote-updates/ed25519_seed.b64
"""
from __future__ import annotations

import argparse
import base64
import binascii
import copy
import json
import sys
from pathlib import Path
from typing import Any, Dict, Optional, Tuple

try:
    from . import manifest_v2 as v2
except ImportError:  # 直接以脚本运行：python3 tools/release/manifest_envelope.py
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import manifest_v2 as v2

ENVELOPE_FIELDS = {"payload", "signature", "key_id"}


def _fail(message: str) -> None:
    raise v2.ManifestError(message)


def _read_json(path: Path) -> Dict[str, Any]:
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, json.JSONDecodeError) as exc:
        _fail(f"无法读取 JSON {path}：{exc}")
    if not isinstance(value, dict):
        _fail(f"{path} 顶层必须是 JSON 对象")
    return value


def _b64encode(data: bytes) -> str:
    return base64.b64encode(data).decode("ascii")


def _b64decode(value: Any, label: str) -> bytes:
    if not isinstance(value, str) or not value:
        _fail(f"信封缺少 {label} 或不是非空字符串")
    try:
        # validate=True 拒绝换行、URL-safe 字母和非标准字母；协议只接受标准 Base64。
        return base64.b64decode(value, validate=True)
    except (binascii.Error, ValueError) as exc:
        _fail(f"信封 {label} 不是合法标准 Base64：{exc}")


def _signed_body(manifest: Dict[str, Any]) -> Dict[str, Any]:
    if manifest.get("manifest_version") != v2.SCHEMA_VERSION:
        _fail(f"旧清单不是 v2：manifest_version={manifest.get('manifest_version')}")
    if not isinstance(manifest.get("signature"), str) or not manifest["signature"]:
        _fail("旧清单缺少顶层 signature，无法生成同源信封")
    body = {key: value for key, value in manifest.items() if key != "signature"}
    if not isinstance(body.get("key_id"), str) or not body["key_id"]:
        _fail("旧清单缺少 key_id")
    return body


def envelope_from_manifest(manifest: Dict[str, Any]) -> Dict[str, Any]:
    """从已签名 v2 清单确定性生成信封；不验证密码学签名。"""
    body = _signed_body(manifest)
    payload = v2.canonical_bytes(body)
    # 先验证旧签名确为 64 字节，避免把明显损坏的输入带入发布流程。
    signature = _b64decode(manifest.get("signature"), "signature")
    if len(signature) != 64:
        _fail(f"旧清单 signature 解码后应为 64 字节，实际 {len(signature)}")
    return {
        "payload": _b64encode(payload),
        "signature": manifest["signature"],
        "key_id": body["key_id"],
    }


def decode_envelope(envelope: Dict[str, Any]) -> Tuple[bytes, bytes, str]:
    if not isinstance(envelope, dict):
        _fail("信封顶层必须是 JSON 对象")
    missing = ENVELOPE_FIELDS - set(envelope)
    if missing:
        _fail(f"信封缺少字段：{', '.join(sorted(missing))}")
    extra = set(envelope) - ENVELOPE_FIELDS
    if extra:
        _fail(f"信封包含未知顶层字段：{', '.join(sorted(extra))}")
    key_id = envelope.get("key_id")
    if not isinstance(key_id, str) or not key_id:
        _fail("信封 key_id 必须是非空字符串")
    payload = _b64decode(envelope.get("payload"), "payload")
    signature = _b64decode(envelope.get("signature"), "signature")
    if len(signature) != 64:
        _fail(f"信封 signature 解码后应为 64 字节，实际 {len(signature)}")
    return payload, signature, key_id


def _check_verified_payload(payload: bytes) -> None:
    """仅在密码学验签通过后解析 payload，拒绝嵌套旧签名的双重格式。"""
    try:
        body = json.loads(payload.decode("utf-8"))
    except (UnicodeError, json.JSONDecodeError) as exc:
        _fail(f"信封 payload 不是合法 UTF-8 JSON：{exc}")
    if not isinstance(body, dict):
        _fail("信封 payload 顶层必须是 JSON 对象")
    if "signature" in body:
        _fail("信封 payload 不得内嵌旧顶层 signature")


def verify_envelope(envelope: Dict[str, Any], public_key: bytes,
                    expected_key_id: str = "") -> bytes:
    """验证信封 key id、签名并返回原始 payload 字节。"""
    payload, signature, key_id = decode_envelope(envelope)
    if expected_key_id and key_id != expected_key_id:
        _fail(f"信封 key_id={key_id} 与预期 {expected_key_id} 不一致")
    if not v2.ed25519_verify(public_key, payload, signature):
        _fail("信封签名验证失败（公钥不匹配、key_id 错误或 payload 被改动）")
    _check_verified_payload(payload)
    return payload


def compare_with_manifest(envelope: Dict[str, Any], manifest: Dict[str, Any],
                         public_key: Optional[bytes] = None,
                         expected_key_id: str = "") -> bytes:
    """验证信封，并要求 payload/key_id/签名与旧 v2 清单完全同源。"""
    payload = verify_envelope(envelope, public_key, expected_key_id) \
        if public_key is not None else decode_envelope(envelope)[0]
    if public_key is None:
        _check_verified_payload(payload)
    expected_body = _signed_body(manifest)
    expected_payload = v2.canonical_bytes(expected_body)
    if payload != expected_payload:
        _fail("信封 payload 与 manifest.json 删除 signature 后的 canonical bytes 不一致")
    if envelope.get("key_id") != expected_body.get("key_id"):
        _fail("信封 key_id 与 manifest.json 不一致")
    if envelope.get("signature") != manifest.get("signature"):
        _fail("信封 signature 与 manifest.json 不一致")
    return payload


def rekey_manifest(manifest: Dict[str, Any], seed: bytes, key_id: str) -> Dict[str, Any]:
    """换钥：只改顶层 key_id/updated_at 并用新种子重签，不改变发布策略。"""
    if not key_id:
        _fail("rekey 需要非空 --key-id")
    _signed_body(manifest)  # 要求 v2 + 旧签名，避免对半成品操作
    updated = copy.deepcopy(manifest)
    updated.pop("signature", None)
    updated["key_id"] = key_id
    updated["updated_at"] = v2.now_iso()
    signed = v2.sign_manifest(updated, seed)
    v2.verify_manifest(signed, v2.ed25519_pubkey(seed))
    return signed


def command_rekey(args: argparse.Namespace) -> int:
    path = Path(args.manifest)
    manifest = _read_json(path)
    seed = v2.load_private_seed(Path(args.key))
    signed = rekey_manifest(manifest, seed, args.key_id)
    out = Path(args.out) if args.out else path
    out.write_text(json.dumps(signed, ensure_ascii=False, indent=2, sort_keys=True) + "\n",
                   encoding="utf-8")
    envelope = envelope_from_manifest(signed)
    envelope_path = Path(args.envelope_out) if args.envelope_out \
        else out.with_name("manifest.sig")
    envelope_path.write_text(json.dumps(envelope, ensure_ascii=False, indent=2) + "\n",
                             encoding="utf-8")
    compare_with_manifest(envelope, signed, v2.ed25519_pubkey(seed), args.key_id)
    print(f"已换钥重签：{out}（key_id={args.key_id}）")
    print(f"同源信封已生成：{envelope_path}")
    return 0


def _public_key(args: argparse.Namespace) -> Optional[bytes]:
    if args.key:
        return v2.ed25519_pubkey(v2.load_private_seed(Path(args.key)))
    if args.pub:
        return v2.load_public_bytes(Path(args.pub))
    return None


def _load_envelope(path: Path) -> Dict[str, Any]:
    return _read_json(path)


def command_generate(args: argparse.Namespace) -> int:
    manifest = _read_json(Path(args.manifest))
    envelope = envelope_from_manifest(manifest)
    if args.key or args.pub:
        public_key = _public_key(args)
        assert public_key is not None
        compare_with_manifest(envelope, manifest, public_key)
    out = Path(args.out) if args.out else Path(args.manifest).with_name("manifest.sig")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(envelope, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"信封已生成：{out}（payload {len(base64.b64decode(envelope['payload']))} B）")
    return 0


def command_verify(args: argparse.Namespace) -> int:
    envelope = _load_envelope(Path(args.envelope))
    public_key = _public_key(args)
    if public_key is None:
        _fail("verify 需要 --key 或 --pub")
    if args.manifest:
        manifest = _read_json(Path(args.manifest))
        expected_key_id = args.expected_key_id or str(manifest.get("key_id", ""))
        compare_with_manifest(envelope, manifest, public_key, expected_key_id)
        print(f"信封签名及与旧清单一致性验证通过：{args.envelope}")
    else:
        verify_envelope(envelope, public_key, args.expected_key_id)
        print(f"信封签名验证通过：{args.envelope}")
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    gen = sub.add_parser("generate", help="从已签名 manifest.json 生成 manifest.sig")
    gen.add_argument("--manifest", required=True)
    gen.add_argument("--out", default="")
    gen.add_argument("--key", default="", help="可选：生成后用私钥自验并交叉核对")
    gen.add_argument("--pub", default="", help="可选：生成后用公钥自验并交叉核对")
    gen.set_defaults(func=command_generate)

    verify = sub.add_parser("verify", help="验证信封，可同时与旧 manifest.json 交叉核对")
    verify.add_argument("--envelope", required=True)
    verify.add_argument("--manifest", default="")
    verify.add_argument("--expected-key-id", default="",
                        help="可选：要求外层 key_id 等于该值；带 --manifest 时默认取旧清单 key_id")
    verify.add_argument("--key", default="")
    verify.add_argument("--pub", default="")
    verify.set_defaults(func=command_verify)

    rekey = sub.add_parser("rekey", help="Mote 换钥：更新 key_id 并用新私钥重签，同时生成信封")
    rekey.add_argument("--manifest", required=True)
    rekey.add_argument("--key", required=True, help="新 Ed25519 私钥（PEM 或种子）")
    rekey.add_argument("--key-id", required=True)
    rekey.add_argument("--out", default="", help="默认覆盖输入 manifest.json")
    rekey.add_argument("--envelope-out", default="", help="默认与输出 JSON 同目录 manifest.sig")
    rekey.set_defaults(func=command_rekey)
    return parser


def main(argv: Optional[list[str]] = None) -> int:
    args = build_parser().parse_args(argv)
    try:
        return int(args.func(args))
    except v2.ManifestError as exc:
        print(f"错误：{exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
