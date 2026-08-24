# PS Vita and PS TV

Vita 1.0 uses a native, low-level GXM renderer and ships with every shader it
needs. No external shader compiler or graphics module is required. The port
runs on PS Vita and PS TV under title ID `AMNE00001`.

The VPK contains only the engine. You must provide a legally owned copy of
*Amnesia: The Dark Descent*; only the Steam release has been tested.

## Install and run

1. Install `Amnesia-Vita-01.00.vpk` with VitaShell.
2. Create `ux0:data/Amnesia/game/`.
3. Copy the Steam `Amnesia The Dark Descent` folder into `game` with VitaShell
   USB or FTP. You may instead copy that folder's contents directly into
   `game`.
4. Launch **Amnesia: The Dark Descent** from LiveArea.

The game accepts either layout:

```text
ux0:data/Amnesia/game/resources.cfg
ux0:data/Amnesia/game/config/main_init.cfg
```

```text
ux0:data/Amnesia/game/Amnesia The Dark Descent/resources.cfg
ux0:data/Amnesia/game/Amnesia The Dark Descent/config/main_init.cfg
```

Do not keep both layouts at once. The game validates the selected Steam data
on first launch without modifying it. No conversion or staging script is
needed.

Saves and settings are stored in `ux0:data/Amnesia/Main/`. To install a Custom
Story, extract it on a computer and copy its complete directory to:

```text
ux0:data/Amnesia/local_resources/custom_stories/<Story Name>/
```

The Vita port does not import ZIP or TAR archives itself.

## Graphics and performance

Vita 1.0 uses one fixed hardware configuration. The 3D scene renders at
360x204 and is presented with menus, text, and the HUD at 960x544. It uses one
direct light per object, reduced-size textures, and a diffuse/emissive material
path. Bloom, projected gobos, cubemap reflections, and spotlight shadows are
disabled. Gamma remains adjustable.

This configuration was the faster profile during testing: feedback from one
physical Vita reported roughly 30 FPS where the previous default produced
about 15 FPS. Performance varies by level and Custom Story, and a locked frame
rate is not guaranteed. Vita3K is useful for compatibility testing but cannot
accurately predict Vita performance or emulate the console's CPU/GPU clocks.

## Controls

- Left stick: move; right stick: look.
- Cross: jump/accept; Circle: crouch/cancel.
- Square: attack or throw; Triangle: lantern.
- L: run or previous page; R: use/pick up.
- Start: pause; Select: inventory.
- D-pad left/right: recent text and quest log.
- D-pad up/down: move a held object farther away or closer.
- Hold R and move the right stick to manipulate interactive objects. Hold R
  briefly before using the right stick to rotate a grabbed object.

Front touch works in menus and inventory, and can open the Journal notification
during play. Rear touch leans left or right; Input Options can use motion tilt
instead. PS TV is detected automatically and uses its controller-only mapping,
with touch and motion disabled. See
[the data-layout reference](../amnesia/src/game/platform/vita/README-data-layout.md)
for the full PS TV mapping.

## Build a Release VPK

The host needs CMake 3.16 or newer, Ninja, Python 3, a POSIX shell, `unzip`, and
VitaSDK. Install these VitaSDK packages:

```sh
vdpm install sdl2 openal-soft libtheora libogg libvorbis zlib libjpeg-turbo
```

Then run from the repository root:

```sh
export VITASDK=/absolute/path/to/vitasdk
export PATH="$VITASDK/bin:$PATH"

test -d HPL2/dependencies/OALWrapper || \
  unzip -qo HPL2/dependencies.zip -d HPL2

amnesia/src/BuildScripts/build-vita.sh
```

The release package is written to:

```text
build/vita/amnesia/game/Amnesia-Vita-01.00.vpk
```

The first build needs network access for pinned source dependencies unless the
matching Corresponding Source package supplies `third-party/`. Reproducible
source packaging, diagnostic variants, exact toolchain revisions, and relinking
instructions are in
[BUILDING-VITA.md](../amnesia/src/game/platform/vita/BUILDING-VITA.md).

## Troubleshooting

- If retail data is rejected, make sure exactly one accepted layout exists and
  filename capitalization matches the Steam installation.
- Purple, striped, or black textures during Vita3K's initial upload burst can
  indicate an old Vita3K Vulkan staging bug. Update Vita3K or try its OpenGL
  renderer. This is not expected on physical hardware.
- For a game problem, copy `ux0:data/Amnesia/debug/hpl.log` before launching
  again. Include the level, reproduction steps, hardware or Vita3K revision,
  and any matching `ux0:data/*.psp2dmp` crash dump in the report.

All campaign maps and demanding Custom Story map-entry tests have passed
automated loading checks, and physical hardware reaches gameplay. Full
playthrough, suspend/resume, long-session, and broad PS TV testing remain
limited; issue reports and contributions are welcome.
