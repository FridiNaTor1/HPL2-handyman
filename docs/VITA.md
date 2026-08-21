# PS Vita and PS TV

The Vita port supports both a handheld PS Vita and PS TV. It detects the
available input capabilities at runtime: handheld systems can use touch and
motion features, while PS TV uses a complete controller layout without
requiring a touchscreen.

Vita uses a purpose-built forward renderer through vitaGL at 960x544. It is a
new, resource-constrained port and has not been tested through the complete
campaign. The current path selects at most four local lights per object, adds
one bounded 256x256 spotlight shadow, and supports authored environment-cubemap
reflections on solid materials. The deferred renderer's SSAO, planar/world
reflections, and complete multi-light shadow path remain unavailable.

## Install the VPK and game data

The VPK contains no retail assets. You need a legal *Amnesia: The Dark
Descent* installation; only Steam data has been tested.

1. Install the release VPK with VitaShell.
2. Legally extract and decrypt `libshacccg.suprx` from software you are
   entitled to use. Either install it at `ur0:/data/libshacccg.suprx`, or copy
   it to `ux0:data/Amnesia/libshacccg.suprx`: on the next launch the game
   validates it and atomically installs it at the standard `ur0:` location.
   An existing lawful PIB installation at
   `ur0:data/external/libshacccg.suprx` is also used directly. The module is
   not included in the VPK or source release.
3. Create `ux0:data/Amnesia/game/`, then use VitaShell USB or FTP to copy your
   Steam installation in either of these forms:

   ```text
   ux0:data/Amnesia/game/resources.cfg
   ux0:data/Amnesia/game/config/main_init.cfg
   ...
   ```

   Alternatively, copy the complete Steam folder without taking its contents
   out first:

   ```text
   ux0:data/Amnesia/game/Amnesia The Dark Descent/resources.cfg
   ux0:data/Amnesia/game/Amnesia The Dark Descent/config/main_init.cfg
   ...
   ```

At startup the game checks the `game` directory and its immediate child
directories, then uses exactly one complete retail root. If duplicate complete
copies are present, it stops instead of guessing which installation to use.
No file conversion or Python script is required.

The final writable-data layout is:

```text
ux0:data/Amnesia/
├── game/                       # retail root, or one folder containing it
├── Main/                       # settings, profiles, and saves
└── local_resources/
```

The repository's `stage-vita-data.py` remains available as an optional desktop
validator for exact filename case, unsafe links, path collisions, and Vita path
lengths. Its `stage` command only makes a validated canonical copy; it does not
convert or patch the retail files. The Vita game does not import archives
directly. Extract each Custom Story on a computer and copy it to
`ux0:data/Amnesia/local_resources/custom_stories/<Story Name>/`.

The complete layout, controls, PS TV behavior, staging checks, logs, and
runtime prerequisite are documented in
[README-data-layout.md](../amnesia/src/game/platform/vita/README-data-layout.md).

On PS TV, the controller-specific gameplay actions are Triangle for Journal,
Square for Lantern, L1 for Attack, R1 for Interact, L2 for Run, R2 for Lean,
L3 for the crosshair toggle, and R3 for Rotate. Cross, Circle, Start, Select,
the sticks, and D-pad retain their handheld roles. Touch and motion controls
are disabled on PS TV.

## Build a Release VPK

### Dependencies

- CMake 3.16 or newer, Ninja, a POSIX shell, `unzip`, and a working VitaSDK.
- VitaSDK packages for SDL2, OpenAL Soft, Theora, Ogg/Vorbis, zlib,
  libjpeg-turbo, math-neon, and the standard Vita import libraries.
- Network access for the first CMake configure. The matching Corresponding
  Source archive can instead supply its vendored `third-party/` trees through
  the FetchContent mappings described in the detailed build document.
- A development checkout's `HPL2/dependencies.zip` archive for OALWrapper and
  legacy headers. The matching Corresponding Source archive already contains
  the required extracted OALWrapper tree.

The currently verified VitaSDK snapshot and exact third-party revisions are
listed in
[BUILDING-VITA.md](../amnesia/src/game/platform/vita/BUILDING-VITA.md).

From the repository root:

```sh
test -d HPL2/dependencies/OALWrapper || \
  unzip -qo HPL2/dependencies.zip -d HPL2

export VITASDK=/absolute/path/to/vitasdk
export PATH="$VITASDK/bin:$PATH"

vdpm install sdl2 openal-soft libtheora libogg libvorbis zlib \
  libjpeg-turbo libmathneon

./amnesia/src/BuildScripts/build-vita.sh
```

Release is the wrapper's default: it uses `CMAKE_BUILD_TYPE=Release`, disables
the FPS/input diagnostics, selects release package metadata, and produces:

```text
build/vita/amnesia/game/Amnesia-Vita-00.10.vpk
```

CMake builds the pinned libpng, DevIL, vitaShaRK, and vitaGL revisions used by
this port. The proprietary shader-extension archive is not a build dependency.
When a complete `third-party/` tree is present in a Corresponding Source
release, the wrapper automatically uses it instead of downloading those
sources.

For a development preview with `RelWithDebInfo`, the FPS overlay, and input
snapshot diagnostics, use a separate build directory:

```sh
HPL2_VITA_BUILD_VARIANT=preview \
VITA_BUILD_DIR="$PWD/build/vita-preview" \
  ./amnesia/src/BuildScripts/build-vita.sh
```

That opt-in build produces
`build/vita-preview/amnesia/game/Amnesia-Vita-Debug-Preview.vpk`; do not publish
it as the normal Release VPK.

Neither `libshacccg.suprx` nor retail game data is a build dependency or a
redistributable package component.
