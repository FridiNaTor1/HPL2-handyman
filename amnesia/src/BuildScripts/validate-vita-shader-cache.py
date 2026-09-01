#!/usr/bin/env python3
"""Validate an exact native-GXM shader-cache directory for VPK packaging."""

from __future__ import annotations

import argparse
import hashlib
import os
from pathlib import Path
import re
import struct
import sys


MANIFEST_NAME = "MANIFEST.sha256"
CACHE_MAGIC = b"HPL2GXPC"
CACHE_FORMAT_VERSION = 1
CACHE_HEADER_SIZE = 64
CACHE_COMPILE_PROFILE = 1
MINIMUM_GXP_SIZE = 12
MAXIMUM_GXP_SIZE = 4 * 1024 * 1024

PROGRAM_NAMES = (
    "VitaForwardSolid",
    "VitaForwardSolidShadow",
    "VitaForwardShadowCaster",
    "VitaForwardSolidCube",
    "VitaForwardSolidShadowCube",
    "VitaForwardTranslucent",
    "VitaForwardSkyBox",
    "VitaForwardBloomThreshold",
    "VitaForwardBloomBlur",
    "VitaForwardSceneComposite",
    "VitaForwardSolidShadowGobo",
    "VitaForwardSceneEffectsComposite",
    "VitaForwardImageTrailAccum",
    "VitaForwardLitDecal",
    "VitaForwardLitDecalShadow",
    "VitaForwardLitDecalShadowGobo",
    "VitaForwardSolidSharedDiffuseAlpha",
    "VitaForwardTranslucentAdd",
    "VitaForwardSolidFastLightMath",
)
STAGES = (("vert", 0), ("frag", 1))

IDENTITY_TABLE_START = (
    "gvExpectedIdentities[eVitaGxmForwardProgram_Count][2] = {"
)
IDENTITY_PATTERN = re.compile(
    r"\{\s*(\d+)u,\s*UINT64_C\(0x([0-9A-Fa-f]{16})\)\s*\}"
)
MANIFEST_LINE = re.compile(
    r"([0-9a-f]{64})  ([A-Za-z0-9][A-Za-z0-9._-]*\.h2gxp)"
)


class CacheValidationError(RuntimeError):
    pass


def fnv1a64(data: bytes) -> int:
    value = 14695981039346656037
    for byte in data:
        value ^= byte
        value = (value * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return value


def expected_catalog(shader_sources: Path) -> dict[str, tuple[int, int, int, int]]:
    try:
        source = shader_sources.read_text(encoding="utf-8")
    except OSError as error:
        raise CacheValidationError(
            f"cannot read shader source identities: {shader_sources}: {error}"
        ) from error
    marker = source.find(IDENTITY_TABLE_START)
    if marker < 0:
        raise CacheValidationError("shader source identity table was not found")
    end = source.find("\n\t\t};", marker)
    if end < 0:
        raise CacheValidationError("shader source identity table is unterminated")
    identities = IDENTITY_PATTERN.findall(source[marker:end])
    expected_count = len(PROGRAM_NAMES) * len(STAGES)
    if len(identities) != expected_count:
        raise CacheValidationError(
            f"shader identity table has {len(identities)} stages, "
            f"expected {expected_count}"
        )

    catalog: dict[str, tuple[int, int, int, int]] = {}
    for program_id, program_name in enumerate(PROGRAM_NAMES):
        for stage_offset, (stage_name, stage_id) in enumerate(STAGES):
            source_size_text, source_hash_text = identities[
                program_id * len(STAGES) + stage_offset
            ]
            source_size = int(source_size_text)
            source_hash = int(source_hash_text, 16)
            filename = (
                f"{program_name}.{stage_name}.{source_hash:016X}.h2gxp"
            )
            catalog[filename] = (
                program_id,
                stage_id,
                source_size,
                source_hash,
            )
    return catalog


def read_manifest(manifest: Path) -> dict[str, str]:
    try:
        lines = manifest.read_text(encoding="ascii").splitlines()
    except (OSError, UnicodeError) as error:
        raise CacheValidationError(
            f"cannot read {MANIFEST_NAME}: {error}"
        ) from error
    if not lines:
        raise CacheValidationError(f"{MANIFEST_NAME} is empty")

    entries: dict[str, str] = {}
    names: list[str] = []
    for line_number, line in enumerate(lines, 1):
        match = MANIFEST_LINE.fullmatch(line)
        if match is None:
            raise CacheValidationError(
                f"{MANIFEST_NAME}:{line_number}: expected lowercase SHA-256, "
                "two spaces, and one cache basename"
            )
        digest, name = match.groups()
        if name in entries:
            raise CacheValidationError(
                f"{MANIFEST_NAME}:{line_number}: duplicate entry {name}"
            )
        entries[name] = digest
        names.append(name)
    if names != sorted(names):
        raise CacheValidationError(
            f"{MANIFEST_NAME} entries must be sorted by filename"
        )
    return entries


def validate_entry(
    path: Path,
    expected_digest: str,
    expected: tuple[int, int, int, int],
) -> None:
    if path.is_symlink() or not path.is_file():
        raise CacheValidationError(f"cache entry is not a regular file: {path.name}")
    try:
        data = path.read_bytes()
    except OSError as error:
        raise CacheValidationError(
            f"cannot read cache entry {path.name}: {error}"
        ) from error
    actual_digest = hashlib.sha256(data).hexdigest()
    if actual_digest != expected_digest:
        raise CacheValidationError(
            f"SHA-256 mismatch for {path.name}: {actual_digest}"
        )
    if len(data) < CACHE_HEADER_SIZE + MINIMUM_GXP_SIZE:
        raise CacheValidationError(f"cache entry is truncated: {path.name}")

    magic = data[:8]
    (
        format_version,
        header_size,
        program_id,
        stage_id,
        source_size,
        compile_profile,
    ) = struct.unpack_from("<6I", data, 8)
    source_hash = struct.unpack_from("<Q", data, 32)[0]
    program_size, reserved_u32 = struct.unpack_from("<2I", data, 40)
    program_hash = struct.unpack_from("<Q", data, 48)[0]
    reserved_u64 = struct.unpack_from("<Q", data, 56)[0]
    expected_program, expected_stage, expected_size, expected_source_hash = expected

    if magic != CACHE_MAGIC:
        raise CacheValidationError(f"invalid cache magic: {path.name}")
    if format_version != CACHE_FORMAT_VERSION or header_size != CACHE_HEADER_SIZE:
        raise CacheValidationError(f"unsupported cache envelope: {path.name}")
    if compile_profile != CACHE_COMPILE_PROFILE:
        raise CacheValidationError(f"wrong cache compile profile: {path.name}")
    if reserved_u32 != 0 or reserved_u64 != 0:
        raise CacheValidationError(f"nonzero reserved cache field: {path.name}")
    if (program_id, stage_id, source_size, source_hash) != expected:
        raise CacheValidationError(
            f"catalog identity mismatch in cache entry: {path.name}"
        )
    if program_id != expected_program or stage_id != expected_stage:
        raise CacheValidationError(f"program/stage mismatch: {path.name}")
    if source_size != expected_size or source_hash != expected_source_hash:
        raise CacheValidationError(f"source identity mismatch: {path.name}")
    if not MINIMUM_GXP_SIZE <= program_size <= MAXIMUM_GXP_SIZE:
        raise CacheValidationError(f"invalid GXP size: {path.name}")
    if len(data) != CACHE_HEADER_SIZE + program_size:
        raise CacheValidationError(f"cache file size mismatch: {path.name}")

    program = data[CACHE_HEADER_SIZE:]
    if fnv1a64(program) != program_hash:
        raise CacheValidationError(f"GXP payload hash mismatch: {path.name}")
    if program[:4] != b"GXP\0":
        raise CacheValidationError(f"invalid GXP signature: {path.name}")
    if struct.unpack_from("<I", program, 8)[0] != len(program):
        raise CacheValidationError(f"GXP declared-size mismatch: {path.name}")


def validate_cache_directory(
    cache_directory: Path,
    shader_sources: Path,
) -> list[str]:
    if cache_directory.is_symlink() or not cache_directory.is_dir():
        raise CacheValidationError(
            f"cache directory is not a regular directory: {cache_directory}"
        )
    manifest = cache_directory / MANIFEST_NAME
    if manifest.is_symlink() or not manifest.is_file():
        raise CacheValidationError(
            f"canonical cache directory is missing {MANIFEST_NAME}"
        )

    expected = expected_catalog(shader_sources)
    checksums = read_manifest(manifest)
    expected_names = sorted(expected)
    manifest_names = sorted(checksums)
    if manifest_names != expected_names:
        missing = sorted(set(expected_names) - set(manifest_names))
        extra = sorted(set(manifest_names) - set(expected_names))
        raise CacheValidationError(
            f"manifest is not the exact {len(PROGRAM_NAMES)}-program/"
            f"{len(expected_names)}-stage catalog "
            f"(missing={missing}, extra={extra})"
        )

    actual_names: list[str] = []
    try:
        children = list(cache_directory.iterdir())
    except OSError as error:
        raise CacheValidationError(
            f"cannot enumerate cache directory: {error}"
        ) from error
    for child in children:
        if child.name == MANIFEST_NAME:
            continue
        if child.is_symlink() or not child.is_file():
            raise CacheValidationError(
                f"unexpected non-file cache member: {child.name}"
            )
        actual_names.append(child.name)
    if sorted(actual_names) != expected_names:
        missing = sorted(set(expected_names) - set(actual_names))
        extra = sorted(set(actual_names) - set(expected_names))
        raise CacheValidationError(
            "cache directory is not the exact manifest set "
            f"(missing={missing}, extra={extra})"
        )

    for name in expected_names:
        validate_entry(cache_directory / name, checksums[name], expected[name])
    return expected_names


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cache-dir", type=Path, required=True)
    parser.add_argument("--shader-sources", type=Path, required=True)
    parser.add_argument(
        "--list-files",
        action="store_true",
        help="print the validated cache basenames for CMake",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)
    cache_directory = Path(os.path.abspath(args.cache_dir))
    shader_sources = Path(os.path.abspath(args.shader_sources))
    try:
        names = validate_cache_directory(
            cache_directory, shader_sources
        )
    except CacheValidationError as error:
        print(f"Vita shader-cache validation failed: {error}", file=sys.stderr)
        return 1
    if args.list_files:
        print("\n".join(names))
    else:
        print(
            f"Validated {len(names)} native-GXM cache entries "
            f"from {cache_directory}"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
