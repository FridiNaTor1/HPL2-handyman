# PS Vita and PS TV

Amnesia uses a purpose-built, low-level GXM forward renderer on PS Vita. It
runs at the Vita's native 960x544 resolution and supports both handheld systems
and PS TV. Touch and motion controls are enabled only when the hardware
provides them; PS TV uses a complete controller layout.

The Release VPK includes the complete validated GXP shader catalog. Playing the
game does not require a separate shader compiler or graphics runtime.

This is a new, resource-constrained port. The rainy-hall intro and several
focused rendering paths have received unattended testing, but the complete
campaign and performance on physical Vita hardware have not yet been verified.
Vita3K is useful for correctness testing, but its frame rate is not a measure
of physical-Vita performance.

## Renderer status

The Vita renderer currently provides:

- up to four stable local lights per object;
- one bounded 256x256 spotlight shadow;
- a static projected 2D gobo for the selected shadow light;
- normal, specular, alpha, emissive, and fog material paths;
- authored cubemap reflections on `SolidDiffuse` materials;
- analytic versions of the game's common radial and spotlight falloff curves;
- a scene-color target, subtle quarter-resolution bloom, and one final gamma
  pass.

The hardware-tuned policy is reapplied at launch. Resolution, texture policy,
filtering, shadows, and post-processing are not exposed as player presets;
Gamma remains adjustable. The target is a stable 60 FPS, but that target is not
yet guaranteed in every scene.

Animated and cube gobos, arbitrary custom falloff maps, SSAO, planar
reflections, multi-light and point-light shadows, water refraction/distortion,
and parallax are not implemented. Translucency and water use conservative
fallbacks. This bounded forward path should not be described as identical to
the desktop or Android high-quality renderer.

## Install the game

The VPK contains the engine but no copyrighted retail assets. You need a legal
copy of *Amnesia: The Dark Descent*; only the Steam version has been tested.

1. Install `Amnesia-Vita-00.50.vpk` with VitaShell.
2. Create `ux0:data/Amnesia/game/`.
3. Use VitaShell USB or FTP to copy either the contents of the Steam game
   directory into `game`, or copy the complete directory itself.

Both layouts are accepted:

```text
ux0:data/Amnesia/game/resources.cfg
ux0:data/Amnesia/game/config/main_init.cfg
```

```text
ux0:data/Amnesia/game/Amnesia The Dark Descent/resources.cfg
ux0:data/Amnesia/game/Amnesia The Dark Descent/config/main_init.cfg
```

The game locates exactly one complete retail root at startup. It stops with an
error if duplicate complete copies are present rather than choosing one
silently. No conversion or Python staging step is required.

Save data, settings, logs, and user-installed custom stories live below:

```text
ux0:data/Amnesia/
├── game/
├── Main/
├── local_resources/custom_stories/
└── debug/
```

Custom Story archives are not opened on Vita. Extract a story on a computer
and copy its directory to
`ux0:data/Amnesia/local_resources/custom_stories/<Story Name>/`.

See
[README-data-layout.md](../amnesia/src/game/platform/vita/README-data-layout.md)
for the full layout, optional desktop validation, controls, PS TV behavior,
and crash-report files.

## Shader catalog

Release validates and loads its bundled 11-program, 22-stage shader catalog
from `app0:/gxm-shader-cache-v1`. A matching validated entry under
`ux0:data/Amnesia/gxm-shader-cache-v1` may override a bundled entry. If an
override is missing or corrupt, Release falls back to the bundled copy. If
neither copy validates, it reports a package-integrity error and stops.

Every playable shader is packaged as a validated GXP program. Developers
changing the catalog must regenerate and validate every affected GXP before
packaging; the reproducibility and provenance records are kept with the
corresponding source release.

## Build a Release VPK

Install CMake 3.16 or newer, Ninja, a POSIX shell, `unzip`, and VitaSDK. The
VitaSDK installation needs SDL2, OpenAL Soft, Theora, Ogg/Vorbis, zlib, and
libjpeg-turbo:

```sh
export VITASDK=/absolute/path/to/vitasdk
export PATH="$VITASDK/bin:$PATH"

vdpm install sdl2 openal-soft libtheora libogg libvorbis zlib \
  libjpeg-turbo
```

From the repository root, extract the development dependencies when needed and
run the build wrapper:

```sh
test -d HPL2/dependencies/OALWrapper || \
  unzip -qo HPL2/dependencies.zip -d HPL2

./amnesia/src/BuildScripts/build-vita.sh
```

Release is the default. It uses optimized package settings, disables developer
diagnostics, validates the exact bundled shader catalog, and creates:

```text
build/vita/amnesia/game/Amnesia-Vita-00.50.vpk
```

The first configure needs network access unless the matching Corresponding
Source archive supplies the pinned `third-party/` sources. Exact toolchain
revisions, offline rebuild details, developer Preview and GXM diagnostic
variants, and release-set creation are documented in
[BUILDING-VITA.md](../amnesia/src/game/platform/vita/BUILDING-VITA.md).

## Vita3K troubleshooting

Some Vita3K revisions have an early-frame Vulkan staging-buffer bug that can
produce striped, black, or purple textures during the game's initial upload
burst. This is an emulator-backend issue, not a guest texture-layout problem
or expected physical-Vita behavior. Use a Vita3K revision containing the
staging-ring fix; OpenGL is the safe workaround on older builds.

Report remaining port issues with the game version, hardware or Vita3K
revision, renderer selection, reproduction steps, and the contents of
`ux0:data/Amnesia/debug/`.
