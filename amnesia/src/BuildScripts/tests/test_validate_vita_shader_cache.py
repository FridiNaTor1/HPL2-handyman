#!/usr/bin/env python3

from __future__ import annotations

import hashlib
import importlib.util
from pathlib import Path
import shutil
import struct
import sys
import tempfile
import unittest


SCRIPT = (
    Path(__file__).resolve().parents[1]
    / "validate-vita-shader-cache.py"
)
SPEC = importlib.util.spec_from_file_location(
    "validate_vita_shader_cache", SCRIPT
)
assert SPEC is not None and SPEC.loader is not None
validator = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = validator
SPEC.loader.exec_module(validator)


class ValidateVitaShaderCacheTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)
        self.cache = self.root / "cache"
        self.cache.mkdir()
        self.sources = self.root / "VitaGxmForwardShaderSources.cpp"
        self.identities = [
            (1000 + index, 0x1000000000000000 + index)
            for index in range(len(validator.PROGRAM_NAMES) * 2)
        ]
        identity_lines = []
        for index in range(0, len(self.identities), 2):
            vertex = self.identities[index]
            fragment = self.identities[index + 1]
            identity_lines.append(
                "\t\t\t{ { %du, UINT64_C(0x%016x) },\n"
                "\t\t\t  { %du, UINT64_C(0x%016x) } },"
                % (vertex[0], vertex[1], fragment[0], fragment[1])
            )
        self.sources.write_text(
            "static const identities\n"
            + validator.IDENTITY_TABLE_START
            + "\n"
            + "\n".join(identity_lines)
            + "\n\t\t};\n",
            encoding="utf-8",
        )
        self.write_complete_cache()

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def make_entry(
        self,
        program_id: int,
        stage_id: int,
        source_size: int,
        source_hash: int,
    ) -> bytes:
        program_size = 48 + program_id * 2 + stage_id
        program = bytearray(program_size)
        program[:4] = b"GXP\0"
        struct.pack_into("<I", program, 8, program_size)
        for index in range(12, program_size):
            program[index] = (index * 37 + program_id * 11 + stage_id) & 0xFF

        header = bytearray(validator.CACHE_HEADER_SIZE)
        header[:8] = validator.CACHE_MAGIC
        struct.pack_into(
            "<6I",
            header,
            8,
            validator.CACHE_FORMAT_VERSION,
            validator.CACHE_HEADER_SIZE,
            program_id,
            stage_id,
            source_size,
            validator.CACHE_COMPILE_PROFILE,
        )
        struct.pack_into("<Q", header, 32, source_hash)
        struct.pack_into("<I", header, 40, program_size)
        struct.pack_into("<Q", header, 48, validator.fnv1a64(program))
        return bytes(header + program)

    def write_manifest(self) -> None:
        lines = []
        for path in sorted(self.cache.glob("*.h2gxp")):
            lines.append(f"{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.name}")
        (self.cache / validator.MANIFEST_NAME).write_text(
            "\n".join(lines) + "\n", encoding="ascii"
        )

    def write_complete_cache(self) -> None:
        for program_id, program_name in enumerate(validator.PROGRAM_NAMES):
            for stage_offset, (stage_name, stage_id) in enumerate(
                validator.STAGES
            ):
                source_size, source_hash = self.identities[
                    program_id * 2 + stage_offset
                ]
                name = (
                    f"{program_name}.{stage_name}."
                    f"{source_hash:016X}.h2gxp"
                )
                (self.cache / name).write_bytes(
                    self.make_entry(
                        program_id,
                        stage_id,
                        source_size,
                        source_hash,
                    )
                )
        self.write_manifest()

    def test_exact_complete_catalog_passes(self) -> None:
        names = validator.validate_cache_directory(self.cache, self.sources)
        self.assertEqual(len(validator.PROGRAM_NAMES) * 2, len(names))
        self.assertEqual(sorted(names), names)

    def test_missing_stage_fails(self) -> None:
        next(self.cache.glob("*.h2gxp")).unlink()
        self.write_manifest()
        with self.assertRaisesRegex(
            validator.CacheValidationError, "exact 19-program/38-stage"
        ):
            validator.validate_cache_directory(self.cache, self.sources)

    def test_extra_file_fails(self) -> None:
        (self.cache / "unexpected.txt").write_text("no\n", encoding="ascii")
        with self.assertRaisesRegex(
            validator.CacheValidationError, "exact manifest set"
        ):
            validator.validate_cache_directory(self.cache, self.sources)

    def test_payload_corruption_fails_after_manifest_is_updated(self) -> None:
        path = next(self.cache.glob("*.h2gxp"))
        data = bytearray(path.read_bytes())
        data[-1] ^= 1
        path.write_bytes(data)
        self.write_manifest()
        with self.assertRaisesRegex(
            validator.CacheValidationError, "GXP payload hash mismatch"
        ):
            validator.validate_cache_directory(self.cache, self.sources)

    def test_source_identity_drift_fails(self) -> None:
        source = self.sources.read_text(encoding="utf-8")
        source = source.replace("1000u", "2000u", 1)
        self.sources.write_text(source, encoding="utf-8")
        with self.assertRaisesRegex(
            validator.CacheValidationError, "catalog identity mismatch"
        ):
            validator.validate_cache_directory(self.cache, self.sources)

    def test_symlinked_entry_fails(self) -> None:
        path = next(self.cache.glob("*.h2gxp"))
        real = self.root / "saved-entry.h2gxp"
        shutil.move(path, real)
        path.symlink_to(real)
        with self.assertRaisesRegex(
            validator.CacheValidationError, "non-file cache member"
        ):
            validator.validate_cache_directory(self.cache, self.sources)

    def test_symlinked_cache_directory_fails_through_cli(self) -> None:
        alias = self.root / "cache-alias"
        alias.symlink_to(self.cache, target_is_directory=True)
        self.assertEqual(
            1,
            validator.main(
                [
                    "--cache-dir",
                    str(alias),
                    "--shader-sources",
                    str(self.sources),
                ]
            ),
        )


if __name__ == "__main__":
    unittest.main()
