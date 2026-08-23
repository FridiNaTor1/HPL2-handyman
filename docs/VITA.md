# PS Vita and PS TV

Vita 0.9 (`00.90`) runs at the Vita's native 960x544 resolution on handheld
systems and PS TV. It uses a purpose-built, low-level GXM forward renderer;
touch and motion controls are enabled only on hardware that provides them, and
PS TV has a complete controller layout. The Release VPK bundles every shader it
needs and requires no external compiler or graphics module.

Automated Vita3K map-load and save probes pass all 33 campaign maps and all 18
tested map-entry targets in the demanding Simulacrum 1.1 Custom Story. These
checks catch startup, map-construction, and save-path failures; they are not
complete playthroughs. Physical Vita and PS TV performance, input,
suspend/resume, and long-session stability still need validation before 1.0.
Emulator frame rate is not a measure of physical-hardware performance.

## Renderer status

The Vita renderer currently provides:

- up to four stable local lights per object;
- one bounded 256x256 spotlight shadow;
- projected spotlight gobos and the game's common light-falloff curves;
- normal, specular, emissive, fog, and lighting-aware alpha/decal paths;
- tuned quarter-resolution bloom and one final gamma pass;
- gameplay distortion, persistent image trails, five-tap radial blur, and the
  authored sepia lookup; and
- map-load and save-path crash fixes plus lower resource churn and peak memory
  use in large maps and demanding Custom Stories.

The hardware-tuned policy is reapplied at launch. Resolution, texture policy,
filtering, shadows, and post-processing are not exposed as player presets;
Gamma remains adjustable. This is a bounded forward path designed for Vita's
hardware limits, so unsupported desktop effects use conservative fallbacks.

## Install the game

The VPK contains the engine but no copyrighted retail assets. You need a legal
copy of *Amnesia: The Dark Descent*; only the Steam version has been tested.

1. Install `Amnesia-Vita-00.90.vpk` with VitaShell.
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

On first launch the game locates exactly one complete retail root and
normalizes its internal data-root selection. It does not rewrite the retail
files. Startup stops with an error if duplicate complete copies are present
rather than choosing one silently. No conversion or Python staging step is
required.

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

## Bundled shaders

Release validates its bundled 13-program, 26-stage shader catalog. An optional
validated writable cache may override individual entries; a missing or corrupt
override falls back to the packaged copy. If neither copy validates, startup
reports a package-integrity error. Normal play needs no external module.

## Build a Release VPK

The exact host and VitaSDK dependencies, verified toolchain revisions, offline
rebuild procedure, diagnostic variants, relink instructions, and release-set
creation are in
[BUILDING-VITA.md](../amnesia/src/game/platform/vita/BUILDING-VITA.md). With
those prerequisites installed, run from the source root:

```sh
export VITASDK=/absolute/path/to/vitasdk
export PATH="$VITASDK/bin:$PATH"

test -d HPL2/dependencies/OALWrapper || \
  unzip -qo HPL2/dependencies.zip -d HPL2

./amnesia/src/BuildScripts/build-vita.sh
```

Release is the default and creates:

```text
build/vita/amnesia/game/Amnesia-Vita-00.90.vpk
```

The first configure needs network access unless the matching Corresponding
Source archive supplies the pinned `third-party/` sources.

## Vita3K troubleshooting

Some Vita3K revisions have an early-frame Vulkan staging-buffer bug that can
produce striped, black, or purple textures during the game's initial upload
burst. This is an emulator-backend issue, not a guest texture-layout problem
or expected physical-Vita behavior. Use a Vita3K revision containing the
staging-ring fix; OpenGL is the safe workaround on older builds.

Report remaining port issues with the game version, hardware or Vita3K
revision, renderer selection, reproduction steps, and the contents of
`ux0:data/Amnesia/debug/`.
