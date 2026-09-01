#!/usr/bin/env python3

from __future__ import annotations

import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "package-vita-source.py"
BUILD_SCRIPT = Path(__file__).resolve().parents[1] / "build-vita.sh"
REPOSITORY_ROOT = BUILD_SCRIPT.parents[3]
SPEC = importlib.util.spec_from_file_location("package_vita_source", SCRIPT)
assert SPEC is not None and SPEC.loader is not None
package_vita_source = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = package_vita_source
SPEC.loader.exec_module(package_vita_source)


class PackageVitaSourceTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.repo = Path(self.temporary.name) / "repo"
        self.release = Path(self.temporary.name) / "release"
        self.repo.mkdir()
        self.release.mkdir()

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def create_oalwrapper(self, contents: bytes = b"source\n") -> Path:
        source = self.repo / package_vita_source.OALWRAPPER_REPOSITORY_PATH
        source.mkdir(parents=True)
        (source / "OAL_Helper.cpp").write_bytes(contents)
        (source / "LICENSE").write_text("zlib\n", encoding="utf-8")
        return source

    def test_local_libpng_is_a_fetch_tree_not_an_sdk_tree(self) -> None:
        self.assertEqual(
            "Amnesia-Vita-01.50",
            package_vita_source.DEFAULT_RELEASE_STEM,
        )
        self.assertEqual(
            "Amnesia Vita 01.50",
            package_vita_source.DEFAULT_RELEASE_LABEL,
        )
        self.assertNotIn(
            "Debug Preview",
            package_vita_source.DEFAULT_RELEASE_LABEL,
        )
        self.assertEqual(
            "libpng-1.6.58",
            package_vita_source.FETCH_TREES["hpl2_vita_png-src"],
        )
        self.assertNotIn("libpng-1.6.58", package_vita_source.SDK_SOURCE_TREES)
        self.assertIn(
            "libpng-1.6.58.tar.xz",
            package_vita_source.ALLOWED_SOURCE_ARTIFACTS,
        )
        self.assertNotIn(
            "libpng-v1.6.58.tar.gz",
            package_vita_source.ALLOWED_SOURCE_ARTIFACTS,
        )
        self.assertNotIn(
            "hpl2_vitashark_source-src", package_vita_source.FETCH_TREES
        )
        self.assertNotIn(
            "vitaShaRK-v.1.5.tar.gz",
            package_vita_source.ALLOWED_SOURCE_ARTIFACTS,
        )
        self.assertIn(
            "HPL2_VITA_PNG=libpng-1.6.58",
            BUILD_SCRIPT.read_text(encoding="utf-8"),
        )
        self.assertIn(
            "generated/vita-shaders/ffp-v-20000020.cg",
            package_vita_source.EXCLUDED_REPOSITORY_PATHS,
        )
        self.assertIn(
            ".h2gxp", package_vita_source.PREBUILT_REPOSITORY_SUFFIXES
        )
        self.assertIn(
            ".spv", package_vita_source.PREBUILT_REPOSITORY_SUFFIXES
        )

    def test_copies_exact_ignored_oalwrapper_tree(self) -> None:
        self.create_oalwrapper()
        snapshot = package_vita_source.required_repository_tree_snapshot(
            self.repo
        )
        package_vita_source.copy_required_repository_tree(
            self.repo, self.release, snapshot
        )

        copied = (
            self.release
            / package_vita_source.OALWRAPPER_REPOSITORY_PATH
            / "OAL_Helper.cpp"
        )
        self.assertEqual(b"source\n", copied.read_bytes())

    def test_missing_direct_tree_fails_even_with_legacy_duplicate(self) -> None:
        legacy = (
            self.repo
            / "third-party/hpl2-legacy-dependencies/external/OALWrapper"
        )
        legacy.mkdir(parents=True)
        (legacy / "OAL_Helper.cpp").write_text("legacy\n", encoding="utf-8")

        with self.assertRaisesRegex(RuntimeError, "required ignored.*missing"):
            package_vita_source.required_repository_tree_snapshot(self.repo)

    def test_destination_collision_fails(self) -> None:
        self.create_oalwrapper()
        snapshot = package_vita_source.required_repository_tree_snapshot(
            self.repo
        )
        destination = (
            self.release / package_vita_source.OALWRAPPER_REPOSITORY_PATH
        )
        destination.mkdir(parents=True)

        with self.assertRaisesRegex(RuntimeError, "destination collision"):
            package_vita_source.copy_required_repository_tree(
                self.repo, self.release, snapshot
            )

    def test_source_drift_is_detected(self) -> None:
        source = self.create_oalwrapper()
        snapshot = package_vita_source.required_repository_tree_snapshot(
            self.repo
        )
        (source / "OAL_Helper.cpp").write_text("changed\n", encoding="utf-8")

        with self.assertRaisesRegex(RuntimeError, "changed while packaging"):
            package_vita_source.require_repository_tree_unchanged(
                self.repo, snapshot
            )

    def test_binary_magic_is_rejected_in_ignored_tree(self) -> None:
        self.create_oalwrapper(b"MZ\x90\x00")

        with self.assertRaisesRegex(RuntimeError, "prohibited PE/DOS binary"):
            package_vita_source.required_repository_tree_snapshot(self.repo)

    def test_only_canonical_shader_cache_entries_are_accepted(self) -> None:
        payload = Path(self.temporary.name) / "entry.h2gxp"
        payload.write_bytes(b"HPL2GXPC\x01\x00\x00\x00")
        canonical_relative = (
            package_vita_source.CANONICAL_SHADER_CACHE_REPOSITORY_PATH
            / payload.name
        )
        package_vita_source.validate_source_entry(
            payload, canonical_relative
        )
        with self.assertRaisesRegex(RuntimeError, "canonical directory"):
            package_vita_source.validate_source_entry(
                payload, Path("generated") / payload.name
            )

    def test_repository_canonical_shader_cache_strictly_validates(self) -> None:
        package_vita_source.validate_repository_shader_cache(REPOSITORY_ROOT)

    def test_sdk_recipe_copy_excludes_unused_vita_dependencies(self) -> None:
        recipes = Path(self.temporary.name) / "VitaSDK-packages"
        recipes.mkdir()
        for name in (
            ".git",
            "SceShaccCgExt",
            "taihen",
            "vitaGL",
            "libmathneon",
            "SDL2",
        ):
            recipe = recipes / name
            recipe.mkdir()
            (recipe / "VITABUILD").write_text(
                f"pkgname={name}\n", encoding="utf-8"
            )

        destination = self.release / "VitaSDK-packages"
        package_vita_source.copy_sdk_recipes(recipes, destination)

        self.assertEqual(
            ["SDL2"], sorted(path.name for path in destination.iterdir())
        )
        self.assertEqual(
            "pkgname=SDL2\n",
            (destination / "SDL2" / "VITABUILD").read_text(
                encoding="utf-8"
            ),
        )

    def test_manifest_paths_do_not_expose_machine_local_roots(self) -> None:
        repository = Path(self.temporary.name) / "private-user/repository"
        build = repository / "build/vita-release"
        sdk = Path(self.temporary.name) / "private-user/vitasdk"
        link_line = (
            f"{build}/amnesia/core2/libHPL2.a "
            f"{repository}/vendor/libLocal.a {sdk}/arm-vita-eabi/lib/libogg.a"
        )

        normalized = package_vita_source.normalize_manifest_paths(
            link_line, repository, build, sdk
        )

        self.assertEqual(
            "${VITA_BUILD_DIR}/amnesia/core2/libHPL2.a "
            "${REPO_ROOT}/vendor/libLocal.a "
            "${VITASDK}/arm-vita-eabi/lib/libogg.a",
            normalized,
        )
        self.assertNotIn(self.temporary.name, normalized)


if __name__ == "__main__":
    unittest.main()
