#!/usr/bin/env python3

from __future__ import annotations

import os
from pathlib import Path
import subprocess
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "build-vita.sh"
REPOSITORY_ROOT = SCRIPT.parents[3]
AMNESIA_CMAKE = REPOSITORY_ROOT / "amnesia/src/CMakeLists.txt"
GAME_CMAKE = REPOSITORY_ROOT / "amnesia/src/game/CMakeLists.txt"
LUX_BASE = REPOSITORY_ROOT / "amnesia/src/game/LuxBase.cpp"
ANDROID_GRADLE = REPOSITORY_ROOT / "amnesia/src/android/app/build.gradle"
VITA_ENTRY_CMAKE = REPOSITORY_ROOT / "amnesia/src/vita/CMakeLists.txt"
HPL2_CMAKE = REPOSITORY_ROOT / "HPL2/core/CMakeLists.txt"
GPU_SHADER_SOURCE = (
    REPOSITORY_ROOT / "HPL2/core/sources/impl/GpuShaderVitaGxm.cpp"
)
VITA_GXM_GRAPHICS_HEADER = (
    REPOSITORY_ROOT / "HPL2/core/include/impl/LowLevelGraphicsVitaGxm.h"
)
VITA_GXM_GRAPHICS_SOURCE = (
    REPOSITORY_ROOT / "HPL2/core/sources/impl/LowLevelGraphicsVitaGxm.cpp"
)


class BuildVitaVariantTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)
        self.sdk = self.root / "vitasdk"
        (self.sdk / "share").mkdir(parents=True)
        (self.sdk / "bin").mkdir()
        (self.sdk / "share/vita.toolchain.cmake").write_text(
            "# test toolchain\n", encoding="utf-8"
        )
        self.capture = self.root / "cmake-arguments.txt"
        fake_cmake = self.sdk / "bin/cmake"
        fake_cmake.write_text(
            "#!/bin/sh\n"
            "{ printf 'CALL\\n'; printf '<%s>\\n' \"$@\"; } "
            '>>"$HPL2_TEST_CMAKE_CAPTURE"\n',
            encoding="utf-8",
        )
        fake_cmake.chmod(0o755)

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def create_game_dependencies(self) -> None:
        library_directory = self.sdk / "arm-vita-eabi/lib"
        library_directory.mkdir(parents=True, exist_ok=True)
        for name in ("libSDL2.a", "libopenal.a", "libtheoradec.a"):
            (library_directory / name).write_bytes(b"test\n")

    def run_release(self, **overrides: str) -> subprocess.CompletedProcess[str]:
        self.create_game_dependencies()
        environment = os.environ.copy()
        environment.pop("HPL2_VITA_FORWARD_SCENE_WIDTH", None)
        environment.pop("HPL2_VITA_FORWARD_SCENE_HEIGHT", None)
        environment.pop("HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT", None)
        environment.pop(
            "HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT", None
        )
        environment.pop(
            "HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT", None
        )
        environment.update(
            {
                "VITASDK": str(self.sdk),
                "HPL2_VITA_BUILD_VARIANT": "release",
                "VITA_BUILD_DIR": str(self.root / "release-build"),
                "HPL2_TEST_CMAKE_CAPTURE": str(self.capture),
                "HPL2_VITA_DEVLINK_HOST": "192.0.2.10",
            }
        )
        environment.update(overrides)
        return subprocess.run(
            [str(SCRIPT)],
            check=False,
            capture_output=True,
            text=True,
            env=environment,
        )

    def test_default_scene_extent_is_forwarded_as_one_pair(self) -> None:
        completed = self.run_release()

        self.assertEqual(0, completed.returncode, completed.stderr)
        arguments = self.capture.read_text(encoding="utf-8")
        self.assertIn("<-DHPL2_VITA_FORWARD_SCENE_WIDTH=480>", arguments)
        self.assertIn("<-DHPL2_VITA_FORWARD_SCENE_HEIGHT=272>", arguments)

    def test_public_release_identity_is_1_5(self) -> None:
        self.assertIn(
            'set(VERSION "1.5.0")',
            AMNESIA_CMAKE.read_text(encoding="utf-8"),
        )
        game_cmake = GAME_CMAKE.read_text(encoding="utf-8")
        self.assertIn(
            'set(HPL2_VITA_VPK_NAME "Amnesia-Vita-01.50.vpk")',
            game_cmake,
        )
        self.assertIn("\n\t\tVERSION 01.50\n", game_cmake)
        lux_base = LUX_BASE.read_text(encoding="utf-8")
        self.assertIn("#define kCurrentVersion_Main 1", lux_base)
        self.assertIn("#define kCurrentVersion_Minor 5", lux_base)
        android_gradle = ANDROID_GRADLE.read_text(encoding="utf-8")
        self.assertIn('versionName "1.5.0"', android_gradle)
        self.assertIn("versionCode 2", android_gradle)

    def test_diagnostic_scene_extent_override_is_forwarded(self) -> None:
        completed = self.run_release(
            HPL2_VITA_FORWARD_SCENE_WIDTH="768",
            HPL2_VITA_FORWARD_SCENE_HEIGHT="435",
        )

        self.assertEqual(0, completed.returncode, completed.stderr)
        arguments = self.capture.read_text(encoding="utf-8")
        self.assertIn("<-DHPL2_VITA_FORWARD_SCENE_WIDTH=768>", arguments)
        self.assertIn("<-DHPL2_VITA_FORWARD_SCENE_HEIGHT=435>", arguments)

    def test_scene_cdram_experiment_defaults_off(self) -> None:
        completed = self.run_release()

        self.assertEqual(0, completed.returncode, completed.stderr)
        arguments = self.capture.read_text(encoding="utf-8")
        self.assertIn(
            "<-DHPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT=OFF>",
            arguments,
        )
        self.assertIn(
            "<-DHPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT=OFF>",
            arguments,
        )
        self.assertIn(
            "<-DHPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT=OFF>",
            arguments,
        )

    def test_diagnostics_scene_cdram_experiment_is_forwarded(self) -> None:
        completed = self.run_release(
            HPL2_VITA_BUILD_VARIANT="diagnostics",
            HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT="ON",
            HPL2_VITA_FORWARD_SCENE_WIDTH="480",
            HPL2_VITA_FORWARD_SCENE_HEIGHT="272",
        )

        self.assertEqual(0, completed.returncode, completed.stderr)
        arguments = self.capture.read_text(encoding="utf-8")
        self.assertIn(
            "<-DHPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT=ON>",
            arguments,
        )

    def test_diagnostics_requires_an_explicit_pc_address(self) -> None:
        completed = self.run_release(
            HPL2_VITA_BUILD_VARIANT="diagnostics",
            HPL2_VITA_DEVLINK_HOST="",
        )

        self.assertEqual(2, completed.returncode)
        self.assertIn("Set HPL2_VITA_DEVLINK_HOST", completed.stderr)
        self.assertFalse(self.capture.exists())

    def test_scene_cdram_experiment_rejects_invalid_value(self) -> None:
        completed = self.run_release(
            HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT="AUTO",
        )

        self.assertEqual(2, completed.returncode)
        self.assertIn("must be ON or OFF", completed.stderr)
        self.assertFalse(self.capture.exists())

    def test_selective_scene_cdram_experiments_are_forwarded(self) -> None:
        for variable, argument in (
            (
                "HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT",
                "<-DHPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT=ON>",
            ),
            (
                "HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT",
                "<-DHPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT=ON>",
            ),
        ):
            with self.subTest(variable=variable):
                if self.capture.exists():
                    self.capture.unlink()
                completed = self.run_release(
                    HPL2_VITA_BUILD_VARIANT="diagnostics",
                    **{variable: "ON"},
                )
                self.assertEqual(0, completed.returncode, completed.stderr)
                arguments = self.capture.read_text(encoding="utf-8")
                self.assertIn(argument, arguments)

    def test_selective_scene_cdram_experiments_reject_invalid_values(
        self,
    ) -> None:
        for variable in (
            "HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT",
            "HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT",
        ):
            with self.subTest(variable=variable):
                completed = self.run_release(**{variable: "AUTO"})
                self.assertEqual(2, completed.returncode)
                self.assertIn("must be ON or OFF", completed.stderr)
                self.assertFalse(self.capture.exists())

    def test_scene_cdram_modes_are_mutually_exclusive(self) -> None:
        conflicting_modes = (
            {
                "HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT": "ON",
                "HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT": "ON",
            },
            {
                "HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT": "ON",
                "HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT": "ON",
            },
        )
        for overrides in conflicting_modes:
            with self.subTest(overrides=overrides):
                completed = self.run_release(**overrides)
                self.assertEqual(2, completed.returncode)
                self.assertIn("CDRAM experiment", completed.stderr)
                self.assertFalse(self.capture.exists())

    def test_scene_extent_rejects_a_partial_pair(self) -> None:
        completed = self.run_release(
            HPL2_VITA_FORWARD_SCENE_WIDTH="480",
        )

        self.assertEqual(2, completed.returncode)
        self.assertIn("must be set together", completed.stderr)
        self.assertFalse(self.capture.exists())

    def test_scene_extent_rejects_invalid_pairs(self) -> None:
        invalid_pairs = (
            ("480px", "272", "positive decimal integer"),
            ("0", "0", "positive decimal integer"),
            ("961", "544", "must not exceed"),
            ("480", "271", "preserve the 30:17"),
        )
        for width, height, expected_error in invalid_pairs:
            with self.subTest(width=width, height=height):
                if self.capture.exists():
                    self.capture.unlink()
                completed = self.run_release(
                    HPL2_VITA_FORWARD_SCENE_WIDTH=width,
                    HPL2_VITA_FORWARD_SCENE_HEIGHT=height,
                )
                self.assertEqual(2, completed.returncode)
                self.assertIn(expected_error, completed.stderr)
                self.assertFalse(self.capture.exists())

    def test_scene_extent_is_a_public_hpl2_build_contract(self) -> None:
        cmake_source = HPL2_CMAKE.read_text(encoding="utf-8")
        public_definitions = (
            "TARGET_COMPILE_DEFINITIONS(HPL2 PUBLIC\n"
            "        HPL2_VITA_FORWARD_SCENE_WIDTH="
            "${HPL2_VITA_FORWARD_SCENE_WIDTH}\n"
            "        HPL2_VITA_FORWARD_SCENE_HEIGHT="
            "${HPL2_VITA_FORWARD_SCENE_HEIGHT})"
        )
        self.assertIn(public_definitions, cmake_source)
        self.assertIn("target_link_libraries(Amnesia HPL2)",
                      GAME_CMAKE.read_text(encoding="utf-8"))

    def test_gxm_smoke_uses_isolated_dependency_free_entry_point(self) -> None:
        build_dir = self.root / "gxm-build"
        environment = os.environ.copy()
        environment.update(
            {
                "VITASDK": str(self.sdk),
                "HPL2_VITA_BUILD_VARIANT": "gxm-smoke",
                "VITA_BUILD_DIR": str(build_dir),
                "HPL2_TEST_CMAKE_CAPTURE": str(self.capture),
            }
        )

        completed = subprocess.run(
            [str(SCRIPT)],
            check=False,
            capture_output=True,
            text=True,
            env=environment,
        )

        self.assertEqual(0, completed.returncode, completed.stderr)
        arguments = self.capture.read_text(encoding="utf-8")
        self.assertIn(
            f"<{REPOSITORY_ROOT / 'amnesia/src/vita/gxm-smoke'}>",
            arguments,
        )
        self.assertNotIn("HPL2_VITA_DEBUG_DIAGNOSTICS", arguments)
        self.assertNotIn("HPL2_VITA_PACKAGE_FLAVOR", arguments)
        self.assertIn("<-DHPL2_VITA_GXM_SMOKE_FRAME_LIMIT=0>", arguments)
        self.assertIn("<-DHPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL=3>", arguments)
        self.assertIn("<Amnesia-Vita-GXM-Smoke.vpk-vpk>", arguments)
        self.assertIn(
            f"VPK: {build_dir / 'Amnesia-Vita-GXM-Smoke.vpk'}",
            completed.stdout,
        )

    def test_runtime_cg_draw_uses_isolated_native_entry_point(self) -> None:
        build_dir = self.root / "gxm-runtime-cg-build"
        environment = os.environ.copy()
        environment.update(
            {
                "VITASDK": str(self.sdk),
                "HPL2_VITA_BUILD_VARIANT": "gxm-runtime-cg-draw",
                "VITA_BUILD_DIR": str(build_dir),
                "HPL2_TEST_CMAKE_CAPTURE": str(self.capture),
            }
        )

        completed = subprocess.run(
            [str(SCRIPT)],
            check=False,
            capture_output=True,
            text=True,
            env=environment,
        )

        self.assertEqual(0, completed.returncode, completed.stderr)
        arguments = self.capture.read_text(encoding="utf-8")
        self.assertIn(
            f"<{REPOSITORY_ROOT / 'amnesia/src/vita/gxm-runtime-cg-draw'}>",
            arguments,
        )
        self.assertNotIn("HPL2_VITA_DEBUG_DIAGNOSTICS", arguments)
        self.assertNotIn("HPL2_VITA_PACKAGE_FLAVOR", arguments)
        self.assertNotIn("HPL2_VITA_CAPTURE_FORWARD_GXP", arguments)
        self.assertIn(
            "<Amnesia-Vita-GXM-Runtime-Cg-Draw.vpk-vpk>", arguments
        )
        self.assertIn(
            f"VPK: {build_dir / 'Amnesia-Vita-GXM-Runtime-Cg-Draw.vpk'}",
            completed.stdout,
        )

    def test_release_forwards_optional_canonical_shader_cache(self) -> None:
        library_directory = self.sdk / "arm-vita-eabi/lib"
        library_directory.mkdir(parents=True)
        for name in ("libSDL2.a", "libopenal.a", "libtheoradec.a"):
            (library_directory / name).write_bytes(b"test\n")
        build_dir = self.root / "release-build"
        cache_dir = self.root / "canonical cache"
        cache_dir.mkdir()
        environment = os.environ.copy()
        environment.update(
            {
                "VITASDK": str(self.sdk),
                "HPL2_VITA_BUILD_VARIANT": "release",
                "HPL2_VITA_CANONICAL_SHADER_CACHE_DIR": str(cache_dir),
                "VITA_BUILD_DIR": str(build_dir),
                "HPL2_TEST_CMAKE_CAPTURE": str(self.capture),
            }
        )

        completed = subprocess.run(
            [str(SCRIPT)],
            check=False,
            capture_output=True,
            text=True,
            env=environment,
        )

        self.assertEqual(0, completed.returncode, completed.stderr)
        arguments = self.capture.read_text(encoding="utf-8")
        self.assertIn(
            f"<-DHPL2_VITA_CANONICAL_SHADER_CACHE_DIR={cache_dir}>",
            arguments,
        )
        self.assertIn(
            "<-DHPL2_VITA_RUNTIME_SHADER_COMPILER=OFF>", arguments
        )
        self.assertIn("<Amnesia-Vita-01.50.vpk-vpk>", arguments)

    def test_preview_keeps_runtime_shader_compiler(self) -> None:
        library_directory = self.sdk / "arm-vita-eabi/lib"
        library_directory.mkdir(parents=True)
        for name in ("libSDL2.a", "libopenal.a", "libtheoradec.a"):
            (library_directory / name).write_bytes(b"test\n")
        build_dir = self.root / "preview-build"
        environment = os.environ.copy()
        environment.update(
            {
                "VITASDK": str(self.sdk),
                "HPL2_VITA_BUILD_VARIANT": "preview",
                "VITA_BUILD_DIR": str(build_dir),
                "HPL2_TEST_CMAKE_CAPTURE": str(self.capture),
            }
        )

        completed = subprocess.run(
            [str(SCRIPT)],
            check=False,
            capture_output=True,
            text=True,
            env=environment,
        )

        self.assertEqual(0, completed.returncode, completed.stderr)
        arguments = self.capture.read_text(encoding="utf-8")
        self.assertIn(
            "<-DHPL2_VITA_RUNTIME_SHADER_COMPILER=ON>", arguments
        )
        self.assertIn("<Amnesia-Vita-Debug-Preview.vpk-vpk>", arguments)

    def test_game_reserves_vita_elf_metadata_headroom(self) -> None:
        cmake_source = GAME_CMAKE.read_text(encoding="utf-8")
        headroom = '"-Wl,--defsym,__sce_headroom=0x10000"'
        self.assertEqual(1, cmake_source.count(headroom))
        self.assertLess(
            cmake_source.index(headroom),
            cmake_source.index("vita_create_self(eboot.bin Amnesia UNSAFE)"),
        )

    def test_vita_newton_disables_unsafe_slp_vector_stores(self) -> None:
        cmake_source = HPL2_CMAKE.read_text(encoding="utf-8")
        option = (
            "TARGET_COMPILE_OPTIONS(Newton PRIVATE "
            "-fno-tree-slp-vectorize)"
        )
        self.assertEqual(1, cmake_source.count(option))
        vita_block = cmake_source.rfind(
            "IF(VITA)", 0, cmake_source.index(option)
        )
        self.assertNotEqual(-1, vita_block)
        self.assertLess(
            cmake_source.index(option),
            cmake_source.index("ENDIF()", vita_block),
        )

    def test_native_gxm_retains_sdl_input_event_window(self) -> None:
        header = VITA_GXM_GRAPHICS_HEADER.read_text(encoding="utf-8")
        source = VITA_GXM_GRAPHICS_SOURCE.read_text(encoding="utf-8")
        minimal_guard = (
            "#if !defined(HPL2_VITA_GXM_MINIMAL_TEST_RUNTIME)"
        )

        self.assertIn("SDL_Window* mpSDLInputWindow;", header)
        self.assertEqual(1, source.count("SDL_CreateWindow("))
        self.assertEqual(1, source.count("SDL_DestroyWindow("))
        self.assertIn("mpSDLInputWindow(NULL)", source)

        create = source.index("SDL_CreateWindow(")
        destroy = source.index("SDL_DestroyWindow(")
        context_init = source.index("if(mGxmContext.IsInitialized())")
        self.assertLess(create, context_init)
        self.assertNotIn(
            "SDL_WINDOW_OPENGL",
            source[create : source.index(";", create)],
        )

        for operation in (create, destroy):
            guard = source.rfind(minimal_guard, 0, operation)
            self.assertNotEqual(-1, guard)
            self.assertGreater(source.index("#endif", guard), operation)

    def test_release_defaults_to_the_repository_shader_cache(self) -> None:
        cmake_source = GAME_CMAKE.read_text(encoding="utf-8")
        self.assertIn(
            '"${CMAKE_CURRENT_SOURCE_DIR}/platform/vita/'
            'gxm-shader-cache-v1"',
            cmake_source,
        )
        self.assertIn(
            'HPL2_VITA_PACKAGE_FLAVOR STREQUAL "release" AND',
            cmake_source,
        )
        self.assertIn(
            "Release Vita packages require the complete canonical native-GXM",
            cmake_source,
        )
        self.assertIn(
            "Preview builds may intentionally exercise the runtime compiler",
            cmake_source,
        )

    def test_release_runtime_compiler_dependencies_are_conditionally_gated(
        self,
    ) -> None:
        entry = VITA_ENTRY_CMAKE.read_text(encoding="utf-8")
        core = HPL2_CMAKE.read_text(encoding="utf-8")
        shader = GPU_SHADER_SOURCE.read_text(encoding="utf-8")

        self.assertIn(
            'HPL2_VITA_PACKAGE_FLAVOR STREQUAL "preview"', entry
        )
        self.assertIn(
            "Release Vita packages are cache-only and cannot include the "
            "runtime shader compiler",
            entry,
        )
        self.assertIn("if(HPL2_VITA_RUNTIME_SHADER_COMPILER)", entry)
        self.assertIn("FetchContent_Declare(hpl2_vitashark_source", entry)
        self.assertIn("IF(HPL2_VITA_RUNTIME_SHADER_COMPILER)", core)
        self.assertIn("sources/impl/VitaShaderCompilerModule.cpp", core)
        self.assertIn("SceShaccCg_stub", core)
        self.assertIn(
            "#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)", shader
        )
        self.assertIn(
            "this cache-only Release build", shader
        )

if __name__ == "__main__":
    unittest.main()
