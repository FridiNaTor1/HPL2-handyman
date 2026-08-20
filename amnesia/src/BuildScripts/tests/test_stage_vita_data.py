#!/usr/bin/env python3

from __future__ import annotations

import importlib.util
import os
from pathlib import Path
import sys
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "stage-vita-data.py"
SPEC = importlib.util.spec_from_file_location("stage_vita_data", SCRIPT)
assert SPEC is not None and SPEC.loader is not None
stage_vita_data = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = stage_vita_data
SPEC.loader.exec_module(stage_vita_data)


class StageVitaDataTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name) / "retail"
        self._create_retail_tree(self.root)

    def tearDown(self) -> None:
        self.temporary.cleanup()

    @staticmethod
    def _create_retail_tree(root: Path) -> None:
        for relative_path in stage_vita_data.REQUIRED_RETAIL_FILES:
            path = root / relative_path
            path.parent.mkdir(parents=True, exist_ok=True)
            if relative_path == "resources.cfg":
                contents = b'<Resources><Directory Path="." /></Resources>\n'
            elif relative_path == "config/main_init.cfg":
                contents = (
                    b'<ConfigFiles Resources="resources.cfg" '
                    b'Directories="materials.cfg" />\n'
                )
            else:
                contents = b"test-data\n"
            path.write_bytes(contents)

    def test_validates_direct_root(self) -> None:
        located = stage_vita_data.locate_retail_root(self.root)
        summary = stage_vita_data.validate_tree(located.path)
        self.assertEqual(self.root, located.path)
        self.assertIsNone(located.wrapper_name)
        self.assertGreaterEqual(
            summary.file_count, len(stage_vita_data.REQUIRED_RETAIL_FILES)
        )
        self.assertGreater(summary.total_bytes, 0)

    def test_finds_one_immediate_wrapper(self) -> None:
        outer = Path(self.temporary.name) / "steam-export"
        outer.mkdir()
        wrapped = outer / "Amnesia The Dark Descent"
        self.root.rename(wrapped)

        located = stage_vita_data.locate_retail_root(outer)
        self.assertEqual(wrapped, located.path)
        self.assertEqual("Amnesia The Dark Descent", located.wrapper_name)

    def test_rejects_ambiguous_wrappers(self) -> None:
        outer = Path(self.temporary.name) / "ambiguous"
        outer.mkdir()
        first = outer / "first"
        second = outer / "second"
        self.root.rename(first)
        self._create_retail_tree(second)

        with self.assertRaisesRegex(
            stage_vita_data.ValidationError, "multiple possible retail roots"
        ):
            stage_vita_data.locate_retail_root(outer)

    def test_rejects_required_path_with_wrong_case(self) -> None:
        (self.root / "config").rename(self.root / "Config")
        with self.assertRaisesRegex(stage_vita_data.ValidationError, "Case mismatch"):
            stage_vita_data.locate_retail_root(self.root)

    def test_rejects_symlink_without_following_it(self) -> None:
        target = Path(self.temporary.name) / "outside.txt"
        target.write_text("outside", encoding="utf-8")
        link = self.root / "linked-outside.txt"
        try:
            link.symlink_to(target)
        except (NotImplementedError, OSError) as error:
            self.skipTest(f"symlinks are unavailable: {error}")

        with self.assertRaisesRegex(stage_vita_data.ValidationError, "Links are not supported"):
            stage_vita_data.validate_tree(self.root)

    def test_rejects_casefold_collision(self) -> None:
        collision = self.root / "collision"
        collision.mkdir()
        (collision / "Story.map").write_text("one", encoding="utf-8")
        (collision / "story.map").write_text("two", encoding="utf-8")
        if len(list(collision.iterdir())) != 2:
            self.skipTest("test filesystem is case-insensitive")

        with self.assertRaisesRegex(stage_vita_data.ValidationError, "path collision"):
            stage_vita_data.validate_tree(self.root)

    def test_rejects_unicode_normalization_collision(self) -> None:
        collision = self.root / "unicode"
        collision.mkdir()
        composed = collision / "caf\u00e9.lang"
        decomposed = collision / "cafe\u0301.lang"
        composed.write_text("one", encoding="utf-8")
        decomposed.write_text("two", encoding="utf-8")
        if len(list(collision.iterdir())) != 2:
            self.skipTest("test filesystem normalizes Unicode names")

        with self.assertRaisesRegex(stage_vita_data.ValidationError, "path collision"):
            stage_vita_data.validate_tree(self.root)

    def test_rejects_runtime_path_over_255_utf8_bytes(self) -> None:
        path = self.root
        for index in range(6):
            path = path / (f"long-{index}-" + "x" * 34)
        path.mkdir(parents=True)
        (path / "file.dat").write_bytes(b"x")

        with self.assertRaisesRegex(stage_vita_data.ValidationError, "maximum 255"):
            stage_vita_data.validate_tree(self.root)

    def test_rejects_nonportable_colon(self) -> None:
        if os.name == "nt":
            self.skipTest("colon cannot be created in Windows filenames")
        (self.root / "bad:name.dat").write_bytes(b"x")
        with self.assertRaisesRegex(stage_vita_data.ValidationError, "Non-portable"):
            stage_vita_data.validate_tree(self.root)

    def test_stages_only_canonical_contents_and_never_overwrites(self) -> None:
        outer = Path(self.temporary.name) / "steam-export"
        outer.mkdir()
        wrapped = outer / "Amnesia"
        self.root.rename(wrapped)
        destination = Path(self.temporary.name) / "vita-transfer" / "game"

        located, summary = stage_vita_data.stage_retail_data(outer, destination)
        self.assertEqual("Amnesia", located.wrapper_name)
        self.assertEqual(destination, summary.root)
        self.assertTrue((destination / "resources.cfg").is_file())
        self.assertFalse((destination / "Amnesia").exists())

        marker = destination / "keep-me.txt"
        marker.write_text("unchanged", encoding="utf-8")
        with self.assertRaisesRegex(stage_vita_data.ValidationError, "refusing to overwrite"):
            stage_vita_data.stage_retail_data(outer, destination)
        self.assertEqual("unchanged", marker.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
