# Building and relinking the PS Vita port

This document covers Release `00.50` (`AMNE00001`), the optional Debug
Preview, and the developer-only GXM diagnostics. It also records the inputs
needed to reproduce the GPL application and replace its statically linked LGPL
components.

## Toolchain

The verified build used VitaSDK snapshot `sdk-20260814.588.1`. Its distribution
archive has SHA-256:

```text
1e919ae684884ec3c81f9706c682c1f7977ff23044d15dbc272d593a034b3bfd
```

The snapshot reports GCC `15.2.0` and these VitaSDK source revisions:

```text
newlib            892f530fa7d696dbca74abfb8fccfec7d21d269d
pthread-embedded  11d2e5722d98c86f33c908fc47b2cf6e55205db5
samples           fe8fbef570f3280586c0c20157146e3faefb2181
vita-headers      4f9b5d712751afef804a44d1d248ab2b358cff4a
vita-toolchain    c527abce028df33f5281e9ed4994c25fcef53c7d
```

Obtain VitaSDK from its official project and verify the snapshot used for a
release. Set `VITASDK` to the extracted SDK root; do not place the SDK or build
directory inside the source archive.

## Build the Release VPK

From the Corresponding Source root:

```sh
export VITASDK=/absolute/path/to/vitasdk
export PATH="$VITASDK/bin:$PATH"

amnesia/src/BuildScripts/build-vita.sh
```

Release is the default. The wrapper configures an optimized build with
developer diagnostics disabled, selects the native GXM renderer, validates the
complete bundled shader catalog, and produces:

```text
build/vita/amnesia/game/Amnesia-Vita-00.50.vpk
```

The release configuration fails if any of the 22 required GXP stages is
missing, extra, stale, corrupt, or does not match its current source identity.
The validated catalog is a direct prerequisite of the VPK target.

When a complete `third-party/` directory is present in the Corresponding
Source archive, the wrapper uses it for an offline build. A development
checkout instead downloads the exact CMake-pinned sources on its first
configure.

## Developer build variants

Use a separate directory for the Debug Preview:

```sh
HPL2_VITA_BUILD_VARIANT=preview \
VITA_BUILD_DIR="$PWD/build/vita-preview" \
  amnesia/src/BuildScripts/build-vita.sh
```

This produces `Amnesia-Vita-Debug-Preview.vpk` with `RelWithDebInfo` and the
FPS/input diagnostics. Do not publish it as the normal Release package.

The standalone GXM smoke package tests display/depth surfaces,
synchronization, shader patching, owned textures, static and dynamic meshes,
blend modes, stencil clipping, depth testing, and presentation without retail
game data:

```sh
HPL2_VITA_BUILD_VARIANT=gxm-smoke \
VITA_BUILD_DIR="$PWD/build/vita-gxm-smoke" \
  amnesia/src/BuildScripts/build-vita.sh
```

It produces `Amnesia-Vita-GXM-Smoke.vpk` and uses only embedded precompiled GXP
programs. Set `HPL2_VITA_GXM_SMOKE_FRAME_LIMIT=600` for an unattended run.

The diagnostic package is not a playable Amnesia build or a substitute for
testing the Release on physical hardware.

## Renderer profiling options

Release enables `HPL2_VITA_FORWARD_SPOT_SHADOWS` and
`HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS`. Maintainers can disable either option
in a separate profiling build to measure its cost on physical hardware. The
normal path also uses a scene-color target, quarter-resolution bloom, and one
final gamma pass.

The bounded forward renderer selects at most four stable local lights per
object and supports one spotlight shadow, one static projected 2D gobo for that
light, analytic common falloff curves, and authored cubemap reflections.
Animated and cube gobos, arbitrary custom falloff maps, SSAO, planar
reflections, multi-light and point-light shadows, refraction/water distortion,
and parallax are outside the current Vita path.

## Reproducible sources and relinking

The normal Release build uses four archives pinned by URL and SHA-256 in CMake:

- libpng `1.6.58`, built against the active VitaSDK/newlib ABI;
- DevIL `1.8.0`;
- the legacy source bundle containing Newton `2.31`;
- AngelScript `2.35.1` commit `5ac1ca8f6168bd18967c49e1036a76ecf200addc`.

The matching source release includes those exact inputs under `third-party/`,
along with the VitaSDK package recipes and source revisions represented by the
final link. `THIRD_PARTY_NOTICES.txt` and `BUILD-MANIFEST.txt` record component
licenses, source locations, checksums, compiler/runtime terms, and the exact
SDK revision.

DevIL, OpenAL Soft, and pthread-embedded are statically linked LGPL components
in Release. To relink with a modified component:

1. Replace its matching source under `third-party/`, or install a modified SDK
   library under a separate VitaSDK prefix.
2. Preserve its public ABI, or update the application to the new ABI.
3. Reconfigure from an empty `VITA_BUILD_DIR` and run `build-vita.sh`.
4. Install the VPK produced by the generated VitaSDK packaging targets.

All application code needed for this relink is supplied under the terms
recorded in the source tree. No proprietary object is a build input.

## Create a matching release set

Freeze the source, final VPK, and unstripped ELF before packaging. The helper
refuses to overwrite an existing release directory and verifies that the
repository does not change while it runs:

```sh
python3 amnesia/src/BuildScripts/package-vita-source.py \
  --vita-build-dir /path/to/frozen-vita-build \
  --vitasdk "$VITASDK" \
  --sdk-source-root /path/to/exact-sdk-library-sources \
  --sdk-recipes-root /path/to/vitasdk-packages-at-recorded-commit \
  --source-artifacts-dir /path/to/verified-upstream-archives \
  --vpk /path/to/Amnesia-Vita-00.50.vpk \
  --elf /path/to/unstripped/Amnesia \
  --output-dir /path/to/empty-release-directory
```

The output contains the VPK, Corresponding Source archive, compressed matching
ELF, `BUILD-MANIFEST.txt`, and `SHA256SUMS`. The helper rejects retail data,
unapproved precompiled shaders, `.git` directories, and build outputs.

## Bundled shader catalog

Release packages the exact cache at `app0:/gxm-shader-cache-v1`. At runtime it
checks a matching writable entry under
`ux0:data/Amnesia/gxm-shader-cache-v1` first and the bundled entry second. Every
entry is checked against its program, stage, source, profile, size, hash, GXP
signature, and GXM program contract.

Normal Release play uses only these packaged GXP programs. Startup and fallback
from a deliberately corrupted writable entry have both been runtime-tested.
Failure of both cache locations stops with a package-integrity error. Retail
Amnesia data is excluded from every build and source package and may be copied
directly from the Steam directory without a staging tool.
