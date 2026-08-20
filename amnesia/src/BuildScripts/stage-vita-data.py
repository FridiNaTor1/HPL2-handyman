#!/usr/bin/env python3
"""Validate and stage legally-owned Amnesia retail data for PS Vita.

This tool intentionally accepts directories, not archives.  It creates a clean
copy whose contents can be transferred directly to ux0:data/Amnesia/game.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import os
from pathlib import Path
import shutil
import stat
import sys
import unicodedata
import uuid


VITA_GAME_ROOT = "ux0:data/Amnesia/game"
MAX_VITA_RUNTIME_PATH_BYTES = 255
MAX_CONFIG_BYTES = 2 * 1024 * 1024

REQUIRED_RETAIL_FILES = (
    "resources.cfg",
    "materials.cfg",
    "config/main_init.cfg",
    "config/game.cfg",
    "config/menu.cfg",
    "config/pre_menu.cfg",
    "config/base_english.lang",
    "config/lang_main/english.lang",
    "maps/main/ch01/00_rainy_hall.map",
    "maps/main/ch01/00_rainy_hall.hps",
    "fonts/eng/menu.fnt",
    "gui/default/gui_def_checkbox_checked.tga",
    "graphics/main_menu/menu_gamma.tga",
    "core/shaders/deferred_base_frag.glsl",
    "sounds/EnemySounds.dat",
    "music/00_event_gallery.ogg",
    "entities/bottle/amnesia/amnesia_bottle.ent",
    "models/hand_objects/lantern/lantern.ho",
    "static_objects/castlebase/castlebase_ceiling.mat",
    "textures/decals/blood_alchemy_circles.mat",
)

REQUIRED_TEXT_MARKERS = {
    "resources.cfg": (b"resources", b"directory"),
    "config/main_init.cfg": (b"configfiles", b"resources", b"directories"),
}


class ValidationError(RuntimeError):
    """Raised when a host tree is unsafe or is not complete retail data."""


@dataclass(frozen=True)
class RetailRoot:
    path: Path
    wrapper_name: str | None


@dataclass(frozen=True)
class ValidationSummary:
    root: Path
    file_count: int
    directory_count: int
    total_bytes: int


def _absolute_path(path: Path) -> Path:
    # Do not resolve(): a symlink supplied as the source must remain visible so
    # it can be rejected rather than silently followed.
    return Path(os.path.abspath(os.fspath(path)))


def _is_junction(path: Path) -> bool:
    checker = getattr(os.path, "isjunction", None)
    return bool(checker and checker(path))


def _require_plain_directory(path: Path, description: str) -> None:
    try:
        mode = path.lstat().st_mode
    except OSError as error:
        raise ValidationError(f"Cannot inspect {description} '{path}': {error}") from error
    if stat.S_ISLNK(mode) or _is_junction(path):
        raise ValidationError(f"{description.capitalize()} must not be a link: {path}")
    if not stat.S_ISDIR(mode):
        raise ValidationError(f"{description.capitalize()} is not a directory: {path}")


def _entries_by_name(directory: Path) -> dict[str, os.DirEntry[str]]:
    try:
        with os.scandir(directory) as entries:
            return {entry.name: entry for entry in entries}
    except OSError as error:
        raise ValidationError(f"Cannot enumerate '{directory}': {error}") from error


def _exact_entry(directory: Path, expected_name: str) -> os.DirEntry[str]:
    entries = _entries_by_name(directory)
    exact = entries.get(expected_name)
    if exact is not None:
        return exact

    expected_key = unicodedata.normalize("NFC", expected_name).casefold()
    mismatches = sorted(
        name for name in entries
        if unicodedata.normalize("NFC", name).casefold() == expected_key
    )
    if mismatches:
        actual = ", ".join(repr(name) for name in mismatches)
        raise ValidationError(
            f"Case mismatch below '{directory}': expected {expected_name!r}, found {actual}."
        )
    raise ValidationError(f"Missing required path: {directory / expected_name}")


def _required_file(root: Path, relative_path: str) -> Path:
    current = root
    components = relative_path.split("/")
    for index, component in enumerate(components):
        entry = _exact_entry(current, component)
        final = index == len(components) - 1
        if entry.is_symlink() or _is_junction(Path(entry.path)):
            raise ValidationError(f"Required path must not be a link: {entry.path}")
        try:
            if final:
                if not entry.is_file(follow_symlinks=False):
                    raise ValidationError(f"Required path is not a file: {entry.path}")
            elif not entry.is_dir(follow_symlinks=False):
                raise ValidationError(f"Required path is not a directory: {entry.path}")
        except OSError as error:
            raise ValidationError(f"Cannot inspect required path '{entry.path}': {error}") from error
        current = Path(entry.path)

    try:
        if current.stat(follow_symlinks=False).st_size <= 0:
            raise ValidationError(f"Required file is empty: {current}")
    except OSError as error:
        raise ValidationError(f"Cannot inspect required file '{current}': {error}") from error
    return current


def validate_required_files(root: Path) -> None:
    _require_plain_directory(root, "retail root")
    required = {
        relative_path: _required_file(root, relative_path)
        for relative_path in REQUIRED_RETAIL_FILES
    }

    for relative_path, markers in REQUIRED_TEXT_MARKERS.items():
        path = required[relative_path]
        try:
            with path.open("rb") as source:
                contents = source.read(MAX_CONFIG_BYTES + 1)
        except OSError as error:
            raise ValidationError(f"Cannot read required config '{path}': {error}") from error
        if len(contents) > MAX_CONFIG_BYTES:
            raise ValidationError(f"Required config is unexpectedly large: {path}")
        lower_contents = contents.lower()
        missing = [marker.decode("ascii") for marker in markers if marker not in lower_contents]
        if missing:
            raise ValidationError(
                f"Required config '{relative_path}' is missing expected markers: "
                + ", ".join(missing)
            )


def _looks_like_exact_retail_root(root: Path) -> bool:
    try:
        validate_required_files(root)
    except ValidationError:
        return False
    return True


def locate_retail_root(source: Path) -> RetailRoot:
    source = _absolute_path(source)
    _require_plain_directory(source, "source")

    if _looks_like_exact_retail_root(source):
        return RetailRoot(source, None)

    candidates: list[Path] = []
    child_directories: list[Path] = []
    for entry in _entries_by_name(source).values():
        path = Path(entry.path)
        if entry.is_symlink() or _is_junction(path):
            continue
        try:
            if entry.is_dir(follow_symlinks=False):
                child_directories.append(path)
                if _looks_like_exact_retail_root(path):
                    candidates.append(path)
        except OSError as error:
            raise ValidationError(f"Cannot inspect possible wrapper '{path}': {error}") from error

    if len(candidates) > 1:
        formatted = ", ".join(str(path) for path in sorted(candidates))
        raise ValidationError(f"Source contains multiple possible retail roots: {formatted}")
    if len(candidates) == 1:
        return RetailRoot(candidates[0], candidates[0].name)

    # A common failure is a single Steam wrapper with incorrectly-cased files.
    # Re-run the precise validator there so the user gets the useful mismatch.
    if len(child_directories) == 1:
        try:
            validate_required_files(child_directories[0])
        except ValidationError as child_error:
            try:
                validate_required_files(source)
            except ValidationError as source_error:
                if "Missing required path" not in str(child_error):
                    raise child_error
                raise source_error

    validate_required_files(source)
    raise AssertionError("validate_required_files unexpectedly returned")


def _validate_component(name: str, relative_path: str) -> None:
    if name in ("", ".", ".."):
        raise ValidationError(f"Invalid empty or relative component: {relative_path!r}")
    if ":" in name or "\\" in name:
        raise ValidationError(f"Non-portable character in path: {relative_path!r}")
    if any(ord(character) < 0x20 or ord(character) == 0x7F for character in name):
        raise ValidationError(f"Control character in path: {relative_path!r}")


def _runtime_path_bytes(relative_path: str) -> int:
    try:
        return len(f"{VITA_GAME_ROOT}/{relative_path}".encode("utf-8"))
    except UnicodeEncodeError as error:
        raise ValidationError(
            f"Path is not valid Unicode and cannot be represented on Vita: {relative_path!r}"
        ) from error


def validate_tree(root: Path) -> ValidationSummary:
    root = _absolute_path(root)
    validate_required_files(root)

    seen_portable_paths: dict[str, str] = {}
    stack: list[tuple[Path, tuple[str, ...]]] = [(root, ())]
    file_count = 0
    directory_count = 1
    total_bytes = 0

    while stack:
        directory, parent_parts = stack.pop()
        entries = _entries_by_name(directory)
        for name in sorted(entries):
            entry = entries[name]
            parts = parent_parts + (name,)
            relative_path = "/".join(parts)
            _validate_component(name, relative_path)

            runtime_bytes = _runtime_path_bytes(relative_path)
            if runtime_bytes > MAX_VITA_RUNTIME_PATH_BYTES:
                raise ValidationError(
                    f"Vita runtime path is {runtime_bytes} UTF-8 bytes (maximum "
                    f"{MAX_VITA_RUNTIME_PATH_BYTES}): {relative_path!r}"
                )

            portable_key = unicodedata.normalize("NFC", relative_path).casefold()
            previous = seen_portable_paths.get(portable_key)
            if previous is not None and previous != relative_path:
                raise ValidationError(
                    "Case-insensitive or Unicode-normalized path collision: "
                    f"{previous!r} conflicts with {relative_path!r}"
                )
            seen_portable_paths[portable_key] = relative_path

            path = Path(entry.path)
            if entry.is_symlink() or _is_junction(path):
                raise ValidationError(f"Links are not supported in Vita game data: {relative_path!r}")
            try:
                mode = entry.stat(follow_symlinks=False).st_mode
            except OSError as error:
                raise ValidationError(f"Cannot inspect '{path}': {error}") from error

            if stat.S_ISDIR(mode):
                directory_count += 1
                stack.append((path, parts))
            elif stat.S_ISREG(mode):
                file_count += 1
                try:
                    total_bytes += entry.stat(follow_symlinks=False).st_size
                except OSError as error:
                    raise ValidationError(f"Cannot size '{path}': {error}") from error
            else:
                raise ValidationError(
                    f"Special filesystem entries are not supported: {relative_path!r}"
                )

    return ValidationSummary(root, file_count, directory_count, total_bytes)


def stage_retail_data(source: Path, destination: Path) -> tuple[RetailRoot, ValidationSummary]:
    retail_root = locate_retail_root(source)
    validate_tree(retail_root.path)

    destination = _absolute_path(destination)
    if os.path.lexists(destination):
        raise ValidationError(f"Destination already exists; refusing to overwrite it: {destination}")
    try:
        destination.parent.mkdir(parents=True, exist_ok=True)
    except OSError as error:
        raise ValidationError(f"Cannot create destination parent '{destination.parent}': {error}") from error

    temporary = destination.parent / (
        f".{destination.name}.vita-stage-{uuid.uuid4().hex}"
    )
    try:
        # Preserve links in the temporary copy.  The second validation rejects
        # them without ever following a target, including if the source changed
        # after its first validation.
        shutil.copytree(retail_root.path, temporary, symlinks=True)
        staged_summary = validate_tree(temporary)
        if os.path.lexists(destination):
            raise ValidationError(
                f"Destination appeared during staging; refusing to overwrite it: {destination}"
            )
        temporary.rename(destination)
    except ValidationError:
        raise
    except OSError as error:
        raise ValidationError(f"Could not stage Vita data: {error}") from error
    finally:
        if os.path.lexists(temporary):
            try:
                mode = temporary.lstat().st_mode
                if stat.S_ISDIR(mode) and not stat.S_ISLNK(mode):
                    shutil.rmtree(temporary)
                else:
                    temporary.unlink()
            except OSError:
                # Preserve the original actionable error.  The UUID-scoped path
                # is printed by the OS error if manual cleanup is ever needed.
                pass

    return retail_root, ValidationSummary(
        destination,
        staged_summary.file_count,
        staged_summary.directory_count,
        staged_summary.total_bytes,
    )


def _format_bytes(byte_count: int) -> str:
    gibibytes = byte_count / (1024.0 * 1024.0 * 1024.0)
    return f"{byte_count} bytes ({gibibytes:.2f} GiB)"


def _print_summary(retail_root: RetailRoot, summary: ValidationSummary) -> None:
    print(f"Retail root: {retail_root.path}")
    if retail_root.wrapper_name is not None:
        print(f"Detected wrapper directory: {retail_root.wrapper_name}")
    print(f"Validated: {summary.file_count} files, {summary.directory_count} directories")
    print(f"Data size: {_format_bytes(summary.total_bytes)}")
    print(f"Vita destination: {VITA_GAME_ROOT}")


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Validate or stage legally-owned Amnesia retail data for PS Vita."
    )
    commands = parser.add_subparsers(dest="command", required=True)

    validate = commands.add_parser("validate", help="validate a retail data directory")
    validate.add_argument("source", type=Path)

    stage = commands.add_parser(
        "stage", help="validate and copy a canonical tree without overwriting"
    )
    stage.add_argument("source", type=Path)
    stage.add_argument("destination", type=Path)
    return parser


def main(arguments: list[str] | None = None) -> int:
    options = _parser().parse_args(arguments)
    try:
        if options.command == "validate":
            retail_root = locate_retail_root(options.source)
            summary = validate_tree(retail_root.path)
        else:
            retail_root, summary = stage_retail_data(
                options.source, options.destination
            )
    except ValidationError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2

    _print_summary(retail_root, summary)
    if options.command == "stage":
        print(f"Staged host directory: {summary.root}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
