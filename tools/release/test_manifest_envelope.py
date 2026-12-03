#!/usr/bin/env python3
"""Mote 专用 manifest.sig 信封生成、验签与双格式一致性测试。"""
from __future__ import annotations

import base64
import copy
import json
import tempfile
import unittest
from pathlib import Path

import manifest_envelope as envelope_tool
import manifest_v2 as v2

HERE = Path(__file__).resolve().parent
VECTOR = json.loads((HERE / "update_envelope_vectors.json").read_text(encoding="utf-8"))


class ManifestEnvelopeTest(unittest.TestCase):
    def setUp(self) -> None:
        self.manifest = copy.deepcopy(VECTOR["manifest"])
        self.envelope = copy.deepcopy(VECTOR["envelope"])
        self.public_key = bytes.fromhex(VECTOR["public_key_hex"])
        self.seed = bytes.fromhex(VECTOR["private_seed_hex"])

    def test_fixed_vector_and_payload_bytes(self) -> None:
        payload = envelope_tool.verify_envelope(self.envelope, self.public_key)
        self.assertEqual(payload.decode("utf-8"), VECTOR["payload"])
        self.assertEqual(payload, v2.canonical_bytes(self.manifest))
        self.assertNotIn(b'"signature"', payload)
        envelope_tool.compare_with_manifest(self.envelope, self.manifest, self.public_key)

    def test_generate_is_deterministic_and_uses_original_signature(self) -> None:
        first = envelope_tool.envelope_from_manifest(self.manifest)
        second = envelope_tool.envelope_from_manifest(self.manifest)
        self.assertEqual(first, self.envelope)
        self.assertEqual(second, first)
        self.assertEqual(first["signature"], self.manifest["signature"])
        self.assertEqual(first["key_id"], self.manifest["key_id"])

    def test_cli_generate_and_verify(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            manifest_path = root / "manifest.json"
            envelope_path = root / "manifest.sig"
            key_path = root / "seed.b64"
            manifest_path.write_text(json.dumps(self.manifest), encoding="utf-8")
            key_path.write_text(VECTOR["private_seed_hex"], encoding="ascii")
            self.assertEqual(envelope_tool.main([
                "generate", "--manifest", str(manifest_path), "--key", str(key_path),
            ]), 0)
            self.assertTrue(envelope_path.is_file())
            self.assertEqual(json.loads(envelope_path.read_text()), self.envelope)
            self.assertEqual(envelope_tool.main([
                "verify", "--envelope", str(envelope_path),
                "--manifest", str(manifest_path), "--key", str(key_path),
            ]), 0)

    def test_tampered_payload_and_signature_rejected(self) -> None:
        for field in ("payload", "signature"):
            with self.subTest(field=field):
                changed = copy.deepcopy(self.envelope)
                raw = bytearray(base64.b64decode(changed[field]))
                raw[0] ^= 1
                changed[field] = base64.b64encode(raw).decode("ascii")
                with self.assertRaises(v2.ManifestError):
                    envelope_tool.verify_envelope(changed, self.public_key)

    def test_wrong_expected_key_id_rejected(self) -> None:
        changed = copy.deepcopy(self.envelope)
        changed["key_id"] = "other-key"
        with self.assertRaises(v2.ManifestError):
            envelope_tool.verify_envelope(changed, self.public_key, "2026-11")
        # 即使签名仍由同一公钥产生，也不能在预期 key id 不一致时通过。
        with self.assertRaises(v2.ManifestError):
            envelope_tool.verify_envelope(self.envelope, self.public_key, "other-key")

    def test_rekey_changes_only_key_metadata_and_resigns_both_formats(self) -> None:
        new_seed = bytes.fromhex("4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb")
        original_platforms = copy.deepcopy(self.manifest["platforms"])
        signed = envelope_tool.rekey_manifest(self.manifest, new_seed, "2026-12")
        self.assertEqual(signed["key_id"], "2026-12")
        self.assertEqual(signed["platforms"], original_platforms)
        self.assertNotEqual(signed["signature"], self.manifest["signature"])
        envelope = envelope_tool.envelope_from_manifest(signed)
        payload = envelope_tool.verify_envelope(
            envelope, v2.ed25519_pubkey(new_seed), "2026-12")
        self.assertEqual(payload, v2.canonical_bytes({
            **{k: v for k, v in signed.items() if k != "signature"},
        }))

    def test_wrong_key_rejected(self) -> None:
        other_seed = bytes.fromhex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f61")
        with self.assertRaises(v2.ManifestError):
            envelope_tool.verify_envelope(self.envelope, v2.ed25519_pubkey(other_seed))

    def test_malformed_envelopes_rejected(self) -> None:
        cases = []
        missing = copy.deepcopy(self.envelope)
        del missing["payload"]
        cases.append(missing)
        cases.append({**self.envelope, "extra": "not-allowed"})
        cases.append({**self.envelope, "payload": "not base64!"})
        cases.append({**self.envelope, "signature": "AAAA"})
        cases.append({**self.envelope, "key_id": ""})
        for index, case in enumerate(cases):
            with self.subTest(index=index):
                with self.assertRaises(v2.ManifestError):
                    envelope_tool.decode_envelope(case)

        # 嵌套旧 signature 的 payload 只有在签名有效、进入验签后内容检查时才拒绝；
        # 不能为检查此字段而提前解析未验签业务内容。
        nested_payload = json.loads(VECTOR["payload"])
        nested_payload["signature"] = self.manifest["signature"]
        # 这里必须保留 nested signature 本身作为 payload 内容，不能用会剔除它的 canonical_bytes。
        nested_bytes = json.dumps(nested_payload, ensure_ascii=False, sort_keys=True,
                                  separators=(",", ":")).encode("utf-8")
        nested = {
            "payload": base64.b64encode(nested_bytes).decode("ascii"),
            "signature": base64.b64encode(v2.ed25519_sign(self.seed, nested_bytes)).decode("ascii"),
            "key_id": "2026-11",
        }
        with self.assertRaises(v2.ManifestError):
            envelope_tool.verify_envelope(nested, self.public_key)

    def test_cross_format_mismatch_rejected(self) -> None:
        changed_manifest = copy.deepcopy(self.manifest)
        changed_manifest["updated_at"] = "2026-12-03T00:00:01Z"
        with self.assertRaises(v2.ManifestError):
            envelope_tool.compare_with_manifest(self.envelope, changed_manifest, self.public_key)

    def test_unsigned_or_non_v2_manifest_rejected(self) -> None:
        unsigned = copy.deepcopy(self.manifest)
        del unsigned["signature"]
        with self.assertRaises(v2.ManifestError):
            envelope_tool.envelope_from_manifest(unsigned)
        wrong_version = copy.deepcopy(self.manifest)
        wrong_version["manifest_version"] = 1
        with self.assertRaises(v2.ManifestError):
            envelope_tool.envelope_from_manifest(wrong_version)


if __name__ == "__main__":
    unittest.main(verbosity=2)
