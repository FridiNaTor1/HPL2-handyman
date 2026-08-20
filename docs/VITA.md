# PS Vita and PS TV

The Vita port supports both a handheld PS Vita and PS TV. It detects the
available input capabilities at runtime: handheld systems can use touch and
motion features, while PS TV uses a complete controller layout without
requiring a touchscreen.

Vita uses a purpose-built forward renderer through vitaGL at 960x544. It is a
new, resource-constrained port and has not been tested through the complete
campaign. Some desktop effects are reduced or unavailable, including the
deferred renderer's SSAO, reflections, and full shadow path.

## Install the VPK and game data

The VPK contains no retail assets. You need a legal *Amnesia: The Dark
Descent* installation; only Steam data has been tested.

1. Install the release VPK with VitaShell.
2. Legally extract and decrypt `libshacccg.suprx` from software you are
   entitled to use, then install it at `ur0:/data/libshacccg.suprx`. It is not
   included in the VPK or source release.
3. Prepare the retail data on a computer with the repository's staging tool:

   ```sh
   python3 amnesia/src/BuildScripts/stage-vita-data.py validate \
     "/path/to/SteamLibrary/steamapps/common/Amnesia The Dark Descent"

   python3 amnesia/src/BuildScripts/stage-vita-data.py stage \
     "/path/to/SteamLibrary/steamapps/common/Amnesia The Dark Descent" \
     "/tmp/amnesia-vita/game"
   ```

4. Transfer the staged `game` directory with VitaShell so the final layout is:

   ```text
   ux0:data/Amnesia/
   ├── game/
   │   ├── resources.cfg
   │   ├── config/
   │   │   └── main_init.cfg
   │   └── ...
   ├── Main/
   └── local_resources/
   ```

There must not be an extra Steam or game-name directory between `game/` and
`resources.cfg`. The Vita game does not import archives directly. Extract each
Custom Story on a computer and copy it to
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
