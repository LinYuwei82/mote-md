#!/usr/bin/env python3
"""release_tag.py 的单元测试：项目前缀、版本/BUILD 来源、递增与不可重打。"""
from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "tools" / "release" / "release_tag.py"


class ParseTest(unittest.TestCase):
    def run_parse(self, tag: str, version: str = "1.3.2"):
        return subprocess.run(
            [sys.executable, str(SCRIPT), "parse", "--tag", tag, "--version", version],
            capture_output=True, text=True, check=False)

    def test_build_from_tag(self) -> None:
        result = self.run_parse("mote-v1.3.2+240")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("build=240", result.stdout)
        self.assertIn("项目：mote", result.stdout)

    def test_legacy_tag_still_parsed(self) -> None:
        result = self.run_parse("v1.3.2+240")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("build=240", result.stdout)

    def test_sh_output(self) -> None:
        result = subprocess.run(
            [sys.executable, str(SCRIPT), "parse", "--tag", "mote-v1.3.2+7",
             "--version", "1.3.2", "--emit", "sh"],
            capture_output=True, text=True, check=False)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("VERSION=1.3.2", result.stdout)
        self.assertIn("BUILD=7", result.stdout)
        self.assertIn("PRODUCT=mote", result.stdout)

    def test_version_mismatch_rejected(self) -> None:
        self.assertEqual(self.run_parse("mote-v1.3.2+10", version="1.3.1").returncode, 2)

    def test_project_prefix_mismatch_rejected(self) -> None:
        self.assertEqual(self.run_parse("xiaotu-v1.3.2+10").returncode, 2)

    def test_bad_tag_rejected(self) -> None:
        for tag in ("release-240", "v1.3.2", "v1.3.2+0", "v1.3.2+abc"):
            self.assertEqual(self.run_parse(tag).returncode, 2, tag)


class CreateTest(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.repo = Path(self.tmp.name) / "mote"
        self.repo.mkdir()
        self.git("init", "-q")
        self.git("config", "user.email", "t@t")
        self.git("config", "user.name", "t")
        (self.repo / "VERSION.txt").write_text("1.0.1\n", encoding="utf-8")
        (self.repo / "BUILD.txt").write_text("8\n", encoding="utf-8")
        self.git("add", ".")
        self.git("commit", "-q", "-m", "init")
        self.git("tag", "-a", "v1.0.0+7", "-m", "old")

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def git(self, *args: str) -> str:
        result = subprocess.run(["git", "-C", str(self.repo), *args],
                                capture_output=True, text=True, check=False)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout.strip()

    def create(self, *extra: str):
        return subprocess.run(
            [sys.executable, str(SCRIPT), "create", "--repo-root", str(self.repo), *extra],
            capture_output=True, text=True, check=False)

    def test_tag_uses_project_prefix_and_build_file(self) -> None:
        result = self.create()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("mote-v1.0.1+8", self.git("tag", "-l", "mote-v1.0.1+8"))
        # 脚本输出的是 resolve() 后的长路径；Windows 临时目录可能是 8.3 短名
        # （RUNNER~1），断言前必须同口径解析。
        self.assertIn(str((self.repo / "BUILD.txt").resolve()), result.stdout)

    def test_build_not_incremented_rejected(self) -> None:
        (self.repo / "BUILD.txt").write_text("7\n", encoding="utf-8")
        self.assertEqual(self.create().returncode, 2)

    def test_missing_build_file_rejected(self) -> None:
        (self.repo / "BUILD.txt").unlink()
        self.assertEqual(self.create().returncode, 2)

    def test_existing_tag_not_reused(self) -> None:
        self.assertEqual(self.create().returncode, 0)
        self.assertEqual(self.create().returncode, 2)

    def test_dry_run_creates_nothing(self) -> None:
        result = self.create("--dry-run")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertNotIn("mote-v1.0.1+8", self.git("tag", "-l"))

    def test_version_comes_from_version_file(self) -> None:
        (self.repo / "VERSION.txt").write_text("1.0.2\n", encoding="utf-8")
        result = self.create()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("mote-v1.0.2+8", self.git("tag", "-l", "mote-v1.0.2+8"))


if __name__ == "__main__":
    unittest.main(verbosity=2)
