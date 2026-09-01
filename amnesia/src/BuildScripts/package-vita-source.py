#!/usr/bin/env python3
"""Create a Vita package's matching corresponding-source/relink release set.

The generated archive rejects proprietary shader modules, Sony
extension-source payloads, retail game data, build directories, and unrelated
prebuilt files. It includes the exact manifest-validated GXP cache shipped in
the VPK, repository source, the four FetchContent trees used by the normal
native-GXM Vita build, and the exact VitaSDK-library source trees/recipes
supplied on the command line. Rendering goes directly through the native GXM
backend, using only the release inputs recorded in the generated manifest.
"""

from __future__ import annotations

import argparse
import hashlib
import lzma
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
from typing import Iterable


DEFAULT_RELEASE_STEM = "Amnesia-Vita-01.50"
DEFAULT_RELEASE_LABEL = "Amnesia Vita 01.50"

# The Vita target compiles this extracted, gitignored tree directly.  A second
# copy also exists in the legacy dependency source bundle, but that is not a
# substitute: CMake applies the Vita compatibility patches to this exact path.
# Keep it at its repository-relative path in Corresponding Source so the
# recorded relink recipe uses the same inputs as the packaged executable.
OALWRAPPER_REPOSITORY_PATH = Path("HPL2/dependencies/OALWrapper")
CANONICAL_SHADER_CACHE_REPOSITORY_PATH = Path(
    "amnesia/src/game/platform/vita/gxm-shader-cache-v1"
)
SHADER_CACHE_VALIDATOR_REPOSITORY_PATH = Path(
    "amnesia/src/BuildScripts/validate-vita-shader-cache.py"
)
SHADER_SOURCE_CATALOG_REPOSITORY_PATH = Path(
    "HPL2/core/sources/impl/VitaGxmForwardShaderSources.cpp"
)

FETCH_TREES = {
    "hpl2_vita_png-src": "libpng-1.6.58",
    "hpl2_vita_devil_source-src": "DevIL-1.8.0",
    "hpl2_legacy_dependencies-src": "hpl2-legacy-dependencies",
    "hpl2_modern_angelscript-src": "AngelScript-2.35.1",
}

SDK_SOURCE_TREES = {
    "SDL2-2.32.8": "SDL2-2.32.8",
    "openal-soft-openal-soft-1.19.1": "OpenAL-Soft-1.19.1",
    "libogg-1.3.6": "libogg-1.3.6",
    "libvorbis-1.3.7": "libvorbis-1.3.7",
    "libtheora-1.2.0": "libtheora-1.2.0",
    "libjpeg-turbo-3.2.0": "libjpeg-turbo-3.2.0",
    "zlib-1.3.2": "zlib-1.3.2",
    "pthread-embedded": "pthread-embedded-11d2e572",
    "newlib": "newlib-892f530",
    "vita-headers": "vita-headers-4f9b5d7",
}

EXPECTED_GIT_HEADS = {
    "pthread-embedded": "11d2e5722d98c86f33c908fc47b2cf6e55205db5",
    "newlib": "892f530fa7d696dbca74abfb8fccfec7d21d269d",
    "vita-headers": "4f9b5d712751afef804a44d1d248ab2b358cff4a",
}
EXPECTED_SDK_RECIPES_HEAD = "86dfbc24554d06a63a7205fe804a1586d11bf8c8"

ALLOWED_SOURCE_ARTIFACTS = {
    "SDL2-2.32.8.tar.gz",
    "libjpeg-turbo-3.2.0.tar.gz",
    "libogg-1.3.6.tar.xz",
    "libpng-1.6.58.tar.xz",
    "libtheora-1.2.0.tar.gz",
    "libvorbis-1.3.7.tar.gz",
    "openal-soft-1.19.1-vita-1.patch",
    "openal-soft-1.19.1.tar.gz",
    "zlib-1.3.2.tar.xz",
}

BANNED_PATH_NAMES = {
    "libshacccg.suprx",
    "sceshacccgext-v1.0.1.tar.gz",
}
BANNED_CONTENT = (
    b"SCE " + b"CONFIDENTIAL",
    b"static const char *" + b"sce_intrinsics",
)

# These tracked files are legacy, Vita-unused prebuilt dependency containers.
# They are deliberately excluded so this release remains a source/relink bundle
# and does not accidentally redistribute unrelated platform binaries.
EXCLUDED_REPOSITORY_PATHS = {
    "HPL2/dependencies.zip",
    "amnesia/src/launcher/glut32.lib",
    # Configure-time shader-policy probe emitted outside the normal build tree.
    "generated/vita-shaders/ffp-v-20000020.cg",
}
PREBUILT_REPOSITORY_SUFFIXES = (
    ".7z", ".a", ".apk", ".bin", ".bz2", ".dll", ".dylib", ".elf",
    ".exe", ".gxp", ".gz", ".h2gxp", ".jar", ".lib", ".o", ".obj",
    ".rar", ".so", ".spv", ".sprx", ".suprx", ".tar", ".tgz", ".vpk",
    ".xz", ".zip",
)
EXCLUDED_SOURCE_TREE_BASENAMES = {
    # Vita-unused binaries shipped in otherwise useful upstream source trees.
    "DevIL.pyd",
    "glut32.lib",
    "gradle-wrapper.jar",
}
PREBUILT_BINARY_MAGIC = (
    (b"!<arch>\n", "static/import archive"),
    (b"\x7fELF", "ELF binary"),
    (b"MZ", "PE/DOS binary"),
    (b"PK\x03\x04", "ZIP/JAR binary container"),
    (b"PK\x05\x06", "empty ZIP/JAR binary container"),
    (b"PK\x07\x08", "spanned ZIP/JAR binary container"),
    (b"\xca\xfe\xba\xbe", "Java class or Mach-O binary"),
    (b"\xfe\xed\xfa\xce", "Mach-O binary"),
    (b"\xfe\xed\xfa\xcf", "Mach-O binary"),
    (b"\xce\xfa\xed\xfe", "Mach-O binary"),
    (b"\xcf\xfa\xed\xfe", "Mach-O binary"),
)


def run(args: list[str], cwd: Path, text: bool = True) -> str | bytes:
    result = subprocess.run(
        args, cwd=cwd, check=True, stdout=subprocess.PIPE,
        stderr=subprocess.PIPE, text=text)
    return result.stdout


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def repository_files(repo: Path) -> list[Path]:
    raw = run(
        ["git", "ls-files", "--cached", "--others", "--exclude-standard", "-z"],
        repo, text=False)
    assert isinstance(raw, bytes)
    files: list[Path] = []
    for encoded in raw.split(b"\0"):
        if not encoded:
            continue
        rel = Path(os.fsdecode(encoded))
        if rel.is_absolute() or ".." in rel.parts or rel.parts[0] == ".git":
            raise RuntimeError(f"unsafe repository path: {rel}")
        rel_name = rel.as_posix()
        if rel_name in EXCLUDED_REPOSITORY_PATHS:
            continue
        lowered_name = rel.name.casefold()
        is_canonical_shader_cache_entry = (
            rel.parent == CANONICAL_SHADER_CACHE_REPOSITORY_PATH and
            rel.suffix.casefold() == ".h2gxp"
        )
        if (lowered_name.endswith(PREBUILT_REPOSITORY_SUFFIXES) and
                not is_canonical_shader_cache_entry):
            raise RuntimeError(
                f"unexpected prebuilt/archive file in repository snapshot: {rel}")
        if "__pycache__" in rel.parts or rel.suffix in {".pyc", ".pyo"}:
            continue
        source = repo / rel
        if source.is_file() or source.is_symlink():
            files.append(rel)
    return sorted(files, key=lambda item: item.as_posix().encode("utf-8"))


def copy_file(source: Path, destination: Path) -> None:
    destination.parent.mkdir(parents=True, exist_ok=True)
    if source.is_symlink():
        target = os.readlink(source)
        if os.path.isabs(target) or ".." in Path(target).parts:
            raise RuntimeError(f"unsafe source symlink: {source} -> {target}")
        destination.symlink_to(target)
    else:
        shutil.copy2(source, destination)


def ignore_source_tree(_directory: str, names: list[str]) -> set[str]:
    return {
        name for name in names
        if name == ".git" or name in EXCLUDED_SOURCE_TREE_BASENAMES
    }


def copy_tree(source: Path, destination: Path) -> None:
    if not source.is_dir():
        raise RuntimeError(f"required source tree is missing: {source}")
    shutil.copytree(source, destination, symlinks=True,
                    ignore=ignore_source_tree)


def ignore_sdk_recipes(_directory: str, names: list[str]) -> set[str]:
    # Keep the pinned recipe snapshot limited to dependencies that participate
    # in the release build and relink path.
    excluded = {
        ".git",
        "SceShaccCgExt",
        "taihen",
        "vitaGL",
        "libmathneon",
    }
    return {name for name in names if name in excluded}


def copy_sdk_recipes(source: Path, destination: Path) -> None:
    if not source.is_dir():
        raise RuntimeError(f"required VitaSDK recipe tree is missing: {source}")
    shutil.copytree(source, destination, symlinks=True,
                    ignore=ignore_sdk_recipes)


def require_git_head(source: Path, expected: str) -> None:
    actual = run(["git", "rev-parse", "HEAD"], source).strip()
    if actual != expected:
        raise RuntimeError(
            f"source revision mismatch for {source}: {actual}, expected {expected}")


def iter_files(root: Path) -> Iterable[Path]:
    for path in sorted(root.rglob("*"), key=lambda item: item.as_posix()):
        if path.is_file() or path.is_symlink():
            yield path


def hash_entry(path: Path) -> str:
    if path.is_symlink():
        return hashlib.sha256(
            b"symlink\0" + os.fsencode(os.readlink(path))).hexdigest()
    return sha256_file(path)


def repository_snapshot(repo: Path, files: list[Path]) -> list[str]:
    return [f"{hash_entry(repo / rel)}  {rel.as_posix()}" for rel in files]


def validate_source_entry(path: Path, relative_path: Path) -> None:
    lowered = relative_path.name.casefold()
    if lowered in BANNED_PATH_NAMES or "sceshacccgext" in lowered:
        raise RuntimeError(f"prohibited source payload: {relative_path}")
    if (relative_path.suffix.casefold() == ".h2gxp" and
            relative_path.parent != CANONICAL_SHADER_CACHE_REPOSITORY_PATH):
        raise RuntimeError(
            f"shader-cache entry is outside the canonical directory: "
            f"{relative_path}"
        )
    if path.is_symlink():
        return

    data = path.read_bytes()
    is_verified_source_archive = (
        len(relative_path.parts) >= 2 and
        relative_path.parts[0] == "third-party" and
        relative_path.parts[1] == "verified-source-archives")
    if not is_verified_source_archive:
        for magic, description in PREBUILT_BINARY_MAGIC:
            if data.startswith(magic):
                raise RuntimeError(
                    f"prohibited {description} in source tree: {relative_path}")
    for marker in BANNED_CONTENT:
        if marker in data:
            raise RuntimeError(
                f"prohibited proprietary marker {marker!r} in {relative_path}")


def validate_release_tree(root: Path) -> list[str]:
    manifest: list[str] = []
    for path in iter_files(root):
        rel = path.relative_to(root)
        validate_source_entry(path, rel)
        manifest.append(f"{hash_entry(path)}  {rel.as_posix()}")
    return manifest


def validate_repository_shader_cache(root: Path) -> None:
    validator = root / SHADER_CACHE_VALIDATOR_REPOSITORY_PATH
    cache = root / CANONICAL_SHADER_CACHE_REPOSITORY_PATH
    sources = root / SHADER_SOURCE_CATALOG_REPOSITORY_PATH
    completed = subprocess.run(
        [
            sys.executable,
            str(validator),
            "--cache-dir",
            str(cache),
            "--shader-sources",
            str(sources),
        ],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        check=False,
    )
    if completed.returncode != 0:
        diagnostic = completed.stderr.strip() or completed.stdout.strip()
        raise RuntimeError(
            "canonical Vita shader cache failed strict validation: "
            f"{diagnostic}"
        )


def required_repository_tree_snapshot(repo: Path) -> list[str]:
    """Validate and hash the exact ignored OALWrapper build input."""
    source = repo / OALWRAPPER_REPOSITORY_PATH
    if not source.is_dir() or source.is_symlink():
        raise RuntimeError(
            "required ignored repository source tree is missing: "
            f"{source}")

    manifest: list[str] = []
    for path in iter_files(source):
        source_relative = path.relative_to(source)
        if ".git" in source_relative.parts:
            continue
        archive_relative = OALWRAPPER_REPOSITORY_PATH / source_relative
        validate_source_entry(path, archive_relative)
        manifest.append(
            f"{hash_entry(path)}  {archive_relative.as_posix()}")
    if not manifest:
        raise RuntimeError(
            f"required ignored repository source tree is empty: {source}")
    return manifest


def require_repository_tree_unchanged(
        repo: Path, expected_snapshot: list[str]) -> None:
    if required_repository_tree_snapshot(repo) != expected_snapshot:
        raise RuntimeError(
            "required ignored repository source changed while packaging: "
            f"{OALWRAPPER_REPOSITORY_PATH}")


def copy_required_repository_tree(
        repo: Path, release_root: Path,
        expected_snapshot: list[str]) -> None:
    """Copy the actual OALWrapper tree without accepting a legacy duplicate."""
    source = repo / OALWRAPPER_REPOSITORY_PATH
    # Revalidate before examining the destination so a legacy/archive copy can
    # never conceal a missing or changed build input at the required path.
    require_repository_tree_unchanged(repo, expected_snapshot)

    destination = release_root / OALWRAPPER_REPOSITORY_PATH
    if destination.exists() or destination.is_symlink():
        raise RuntimeError(
            "required repository source destination collision: "
            f"{destination}")

    shutil.copytree(
        source, destination, symlinks=True,
        ignore=lambda _directory, names: {name for name in names
                                          if name == ".git"})

    # Detect both an in-flight source mutation and an incomplete/altered copy.
    require_repository_tree_unchanged(repo, expected_snapshot)
    copied_snapshot = []
    for path in iter_files(destination):
        rel = OALWRAPPER_REPOSITORY_PATH / path.relative_to(destination)
        validate_source_entry(path, rel)
        copied_snapshot.append(f"{hash_entry(path)}  {rel.as_posix()}")
    if copied_snapshot != expected_snapshot:
        raise RuntimeError(
            "required repository source copy differs from its snapshot: "
            f"{OALWRAPPER_REPOSITORY_PATH}")


def normalized_tar_info(info: tarfile.TarInfo, epoch: int) -> tarfile.TarInfo:
    info.uid = 0
    info.gid = 0
    info.uname = "root"
    info.gname = "root"
    info.mtime = epoch
    if info.isfile():
        info.mode = 0o755 if info.mode & 0o111 else 0o644
    elif info.isdir():
        info.mode = 0o755
    return info


def command_version(command: list[str]) -> str:
    try:
        return subprocess.run(
            command, check=True, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, text=True).stdout.splitlines()[0]
    except (OSError, subprocess.CalledProcessError, IndexError):
        return "unavailable"


def normalize_manifest_paths(
        value: str, repo: Path, vita_build: Path, sdk: Path) -> str:
    """Replace machine-local build roots with reproducible placeholders."""

    replacements = (
        (str(vita_build.resolve()), "${VITA_BUILD_DIR}"),
        (str(repo.resolve()), "${REPO_ROOT}"),
        (str(sdk.resolve()), "${VITASDK}"),
    )
    normalized = value
    for source, replacement in sorted(
            replacements, key=lambda item: len(item[0]), reverse=True):
        normalized = normalized.replace(source, replacement)
    return normalized


def write_manifest(
        path: Path, repo: Path, vita_build: Path, sdk: Path,
        vpk: Path, elf: Path | None, source_lines: list[str],
        release_label: str) -> None:
    head = run(["git", "rev-parse", "HEAD"], repo).strip()
    status = run(["git", "status", "--short", "--untracked-files=all"], repo)
    diff = run(["git", "diff", "--binary", "HEAD"], repo, text=False)
    assert isinstance(diff, bytes)
    link_line = "unavailable"
    build_ninja = vita_build / "build.ninja"
    if build_ninja.is_file():
        for line in build_ninja.read_text(errors="replace").splitlines():
            if line.startswith("  LINK_LIBRARIES =") and "libHPL2.a" in line:
                link_line = line.removeprefix("  LINK_LIBRARIES = ")
                break
    link_line = normalize_manifest_paths(link_line, repo, vita_build, sdk)
    sdk_info = (sdk / "version_info.txt")
    sdk_text = sdk_info.read_text(errors="replace").strip() \
        if sdk_info.is_file() else "missing version_info.txt"
    tree_digest = hashlib.sha256(
        ("\n".join(source_lines) + "\n").encode("utf-8")).hexdigest()
    lines = [
        f"{release_label} build manifest",
        "",
        f"Git HEAD: {head}",
        f"Source-file manifest SHA-256: {tree_digest}",
        f"Tracked binary diff SHA-256: {hashlib.sha256(diff).hexdigest()}",
        f"VPK SHA-256: {sha256_file(vpk)}",
        f"VPK size: {vpk.stat().st_size}",
    ]
    if elf is not None:
        lines += [
            f"Unstripped ELF SHA-256: {sha256_file(elf)}",
            f"Unstripped ELF size: {elf.stat().st_size}",
        ]
    lines += [
        f"Python: {command_version(['python3', '--version'])}",
        f"CMake: {command_version(['cmake', '--version'])}",
        f"Ninja: {command_version(['ninja', '--version'])}",
        "",
        "VitaSDK version_info.txt:",
        sdk_text,
        "",
        "Final static link libraries:",
        link_line,
        "",
        "Git status captured for this source snapshot:",
        status.rstrip(),
        "",
        "The source archive includes the exact validated GXP cache shipped in",
        "the VPK, but excludes Amnesia retail data, proprietary shader-compiler",
        "modules and extensions, .git directories, and build outputs.",
        "It also excludes the Vita-unused legacy HPL2/dependencies.zip and",
        "amnesia/src/launcher/glut32.lib prebuilt desktop dependency files.",
        "The configure-time generated/vita-shaders probe is also omitted.",
    ]
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def parse_args() -> argparse.Namespace:
    script_repo = Path(__file__).resolve().parents[3]
    parser = argparse.ArgumentParser()
    parser.add_argument("--repo-root", type=Path, default=script_repo)
    parser.add_argument("--vita-build-dir", type=Path, required=True)
    parser.add_argument("--vitasdk", type=Path,
                        default=Path(os.environ.get("VITASDK", "")))
    parser.add_argument("--sdk-source-root", type=Path, required=True)
    parser.add_argument("--sdk-recipes-root", type=Path, required=True)
    parser.add_argument("--source-artifacts-dir", type=Path)
    parser.add_argument("--vpk", type=Path, required=True)
    parser.add_argument("--elf", type=Path)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--release-stem", default=DEFAULT_RELEASE_STEM)
    parser.add_argument("--release-label", default=DEFAULT_RELEASE_LABEL)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    repo = args.repo_root.resolve()
    vita_build = args.vita_build_dir.resolve()
    sdk = args.vitasdk.resolve()
    output = args.output_dir.resolve()
    vpk = args.vpk.resolve()
    elf = args.elf.resolve() if args.elf else None
    release_stem = args.release_stem
    release_label = args.release_label.strip()
    if (not release_stem or release_stem in {".", ".."} or
            Path(release_stem).name != release_stem or
            any(char in release_stem for char in "\\/:\0")):
        raise RuntimeError("--release-stem must be one safe filename component")
    if not release_label or "\n" in release_label or "\r" in release_label:
        raise RuntimeError("--release-label must be one nonempty line")
    if not (repo / ".git").exists():
        raise RuntimeError(f"not a Git worktree: {repo}")
    if not (sdk / "share/vita.toolchain.cmake").is_file():
        raise RuntimeError("--vitasdk must name the exact VitaSDK root")
    if not vpk.is_file() or (elf is not None and not elf.is_file()):
        raise RuntimeError("final VPK/ELF is missing")
    output.mkdir(parents=True, exist_ok=True)

    final_archive = output / f"{release_stem}-source.tar.xz"
    final_vpk = output / vpk.name
    final_elf_xz = output / f"{release_stem}-relink.elf.xz"
    for target in (final_archive, final_vpk, output / "BUILD-MANIFEST.txt",
                   output / "SHA256SUMS"):
        if target.exists():
            raise RuntimeError(f"refusing to overwrite release output: {target}")
    if elf is not None and final_elf_xz.exists():
        raise RuntimeError(f"refusing to overwrite release output: {final_elf_xz}")

    required_tree_before = required_repository_tree_snapshot(repo)
    validate_repository_shader_cache(repo)
    repo_files_before = repository_files(repo)
    repo_snapshot_before = repository_snapshot(repo, repo_files_before)
    epoch = int(run(["git", "show", "-s", "--format=%ct", "HEAD"], repo).strip())
    with tempfile.TemporaryDirectory(prefix="amnesia-vita-source-",
                                     dir=output) as temp_name:
        temp = Path(temp_name)
        release_root = temp / f"{release_stem}-source"
        release_root.mkdir()
        for rel in repo_files_before:
            copy_file(repo / rel, release_root / rel)
        copy_required_repository_tree(
            repo, release_root, required_tree_before)

        metadata = release_root / "release-metadata"
        metadata.mkdir()
        (metadata / "GIT-HEAD.txt").write_text(
            run(["git", "rev-parse", "HEAD"], repo).strip() + "\n")
        (metadata / "GIT-STATUS.txt").write_text(
            run(["git", "status", "--short", "--untracked-files=all"], repo))
        diff = run(["git", "diff", "--binary", "HEAD"], repo, text=False)
        assert isinstance(diff, bytes)
        (metadata / "GIT-DIFF.patch").write_bytes(diff)

        third_party = release_root / "third-party"
        third_party.mkdir()
        deps_root = vita_build / "_deps"
        for source_name, destination_name in FETCH_TREES.items():
            copy_tree(deps_root / source_name, third_party / destination_name)
        for source_name, destination_name in SDK_SOURCE_TREES.items():
            source_tree = args.sdk_source_root.resolve() / source_name
            if source_name in EXPECTED_GIT_HEADS:
                require_git_head(source_tree, EXPECTED_GIT_HEADS[source_name])
            copy_tree(source_tree,
                      third_party / destination_name)
        require_git_head(args.sdk_recipes_root.resolve(),
                         EXPECTED_SDK_RECIPES_HEAD)
        copy_sdk_recipes(args.sdk_recipes_root.resolve(),
                         third_party / "VitaSDK-packages-86dfbc2")

        if args.source_artifacts_dir:
            artifacts_dest = third_party / "verified-source-archives"
            artifacts_dest.mkdir()
            artifact_root = args.source_artifacts_dir.resolve()
            for name in sorted(ALLOWED_SOURCE_ARTIFACTS):
                source = artifact_root / name
                if source.is_file():
                    shutil.copy2(source, artifacts_dest / name)

        validate_repository_shader_cache(release_root)
        source_lines = validate_release_tree(release_root)
        (metadata / "SOURCE-FILES.sha256").write_text(
            "\n".join(source_lines) + "\n", encoding="utf-8")
        manifest = metadata / "BUILD-MANIFEST.txt"
        write_manifest(manifest, repo, vita_build, sdk, vpk, elf,
                       source_lines, release_label)
        validate_release_tree(release_root)

        with tarfile.open(final_archive, "w:xz", format=tarfile.PAX_FORMAT,
                          preset=6) as archive:
            archive.add(release_root, arcname=release_root.name,
                        recursive=True,
                        filter=lambda info: normalized_tar_info(info, epoch))
        shutil.copy2(vpk, final_vpk)
        shutil.copy2(manifest, output / "BUILD-MANIFEST.txt")
        if elf is not None:
            with elf.open("rb") as source, lzma.open(
                    final_elf_xz, "wb", preset=6) as destination:
                shutil.copyfileobj(source, destination, 1024 * 1024)

    repo_files_after = repository_files(repo)
    if (repo_files_after != repo_files_before or
            repository_snapshot(repo, repo_files_after) != repo_snapshot_before):
        raise RuntimeError("repository source changed while packaging")
    require_repository_tree_unchanged(repo, required_tree_before)
    release_files = [final_vpk, final_archive, output / "BUILD-MANIFEST.txt"]
    if elf is not None:
        release_files.append(final_elf_xz)
    checksum_lines = [
        f"{sha256_file(path)}  {path.name}" for path in release_files]
    (output / "SHA256SUMS").write_text(
        "\n".join(checksum_lines) + "\n", encoding="utf-8")
    print(f"Source archive: {final_archive}")
    print(f"Release checksums: {output / 'SHA256SUMS'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
