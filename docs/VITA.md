# PS Vita and PS TV

Vita 1.5 uses a native, low-level GXM renderer and ships with every shader it
needs. No external shader compiler or graphics module is required. The port
runs on PS Vita and PS TV under title ID `AMNE00001`.

The VPK contains only the engine. You must provide a legally owned copy of
*Amnesia: The Dark Descent*; only the Steam release has been tested.

## Install and run

1. Install `Amnesia-Vita-01.50.vpk` with VitaShell.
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
on first launch without modifying it. No staging script or in-place data
conversion is required.

Saves and settings are stored in `ux0:data/Amnesia/Main/`. To install a Custom
Story, extract it on a computer and copy its complete directory to:

```text
ux0:data/Amnesia/local_resources/custom_stories/<Story Name>/
```

The Vita port does not import ZIP or TAR archives itself.

## Loading optimization and caches

First launch offers **Optimize now** and **Play now**. Optimization creates a
Vita-sized retail texture cache in
`ux0:data/Amnesia/cache/textures-v1/`; it never rewrites or removes the copied
Steam files. The task checks free space, reports progress, and may be cancelled
and resumed. Choosing **Play now** starts the game without prebuilding the
cache. You can run or resume it later with **Optimize game data** in Graphics
Options.

The source DDS textures are already BC/DXT block-compressed, so this is not a
transcoding or recompression pass. The eager pass covers compatible retained,
non-animated 2D textures referenced by material files. For supported DDS files,
the Vita reads only the authored mip level selected for its fixed texture size
instead of decoding or reading discarded levels; supported files outside the
eager set use that direct path without a prebuilt cache. A cache entry stores
the selected mip in a smaller file matched to the source's canonical path, byte
size, and modification time, and validates the cached payload by hash. Custom
Stories are not scanned during the first-run pass; compatible story textures
are cached lazily when first used, and their originals are also preserved.
Unsupported or unusual DDS files continue through the regular loader.

A deliberately replaced source that preserves both its byte size and
modification time cannot be distinguished without rereading its contents on
every hit. After such a replacement, delete `textures-v1/` while the game is
closed to invalidate the derived entries.

The renderer also avoids loading authored material channels that the fixed
Vita renderer cannot sample. Diffuse, alpha, illumination, dissolve, and
special textures remain available; disabled normal, specular, and height
inputs are skipped before file lookup. Cubemap inputs remain available in
builds that include the Vita cubemap-reflection path.

Campaign and Custom Story maps build versioned writable caches in
`ux0:data/Amnesia/cache/maps-v1/` after a source load. A matching cache lets a
later visit reuse prepared static physics and GXM mesh data rather than
rebuilding it. Its identity includes the canonical source path, size,
modification time, full map-content hash, relevant load flags, and a
canonical path, size, modification time, and full-content fingerprint of every
referenced static-object file. A changed source map, incompatible cache
version, changed dependency, or invalid cache falls back safely to the source
map.

Map-cache writes start only when at least 256 MiB is free on `ux0:`. This keeps
a 128 MiB reserve beside the bounded 128 MiB maximum cache file. When the check
fails, the source-loaded map remains playable and only the derived cache write
is skipped.

The `textures-v1/` and `maps-v1/` directories are derived and disposable. With
the game closed, you may delete either to reclaim its space or force a rebuild;
the next launch and map loads recreate entries as needed. Loading-time
improvements vary by level and storage, and still need broader measurement on
physical hardware.

### Optional installation compaction

After verifying the game and keeping a recoverable Steam copy, you may select
**Compact installation** in Graphics Options. This is separate from texture
optimization and is the only step here that removes source files. It scans a
narrow allowlist of files the Vita cannot use:

- `.exe`, `.dll`, `.pdb`, `.bat`, `.cmd`, `.dylib`, `.so`, and `.so.1` files;
- the exact top-level file `super_secret.rar`;
- non-DDS regular files below the top-level `redist/`, `directx/`, and
  `_commonredist/` directories; and
- old retail `.map_cache` and `.map_cache_fastload` files made for the
  incompatible PC physics version.

The review runs in the background, can be cancelled, and pages through every
exact absolute target path on-device before showing the file count and byte
total and requiring two separate confirmations. Only printable-ASCII paths are
eligible, so a filename the Vita UI cannot render exactly is kept. The game
rebuilds and verifies the reviewed plan before removal, checks each file again,
and synchronizes an audit journal in
`ux0:data/Amnesia/cache/compaction-v1.journal`. Texture files and every file in
a Custom Story are outside the allowlist and are never selected.

Compaction can be cancelled, but files already removed before cancellation
remain removed and journaled. Recopy the affected files from your legal Steam
installation to restore them. This step is optional and is not required for
the loading caches above.

## Graphics and performance

Vita uses one fixed hardware configuration. At startup, the port requests the
highest stock clock set: 444 MHz ARM CPU, 222 MHz bus, 222 MHz GPU, and 166 MHz
GPU XBAR. Physical-hardware testing selected a 480x272 internal 3D scene as the
Vita 1.5 production baseline; menus, text, the HUD, touch coordinates, and final
output remain at 960x544. This substantially reduces GPU fill and bandwidth
cost compared with the earlier 768x435 experiment without making the UI harder
to read.

The 1.5 renderer evaluates supported distortion, persistent image trails,
radial blur, sepia, and gamma through bounded scene-resolution effects passes
before the native-resolution final composite. Loading and frame-time work also
reduces map/resource churn, reads only the selected mip from compatible DDS
textures, streams larger compressed one-shot sounds, avoids blocking the game
thread while audio sources are prepared, and narrowly warms known authored
sounds that otherwise hitch during visible gameplay. These changes reduce
loading pauses and audio/effect stutter; results still vary with the level,
Custom Story, and memory-card storage.

The fixed renderer uses one direct light per object, reduced-size textures,
lighting-aware decals, and a diffuse/emissive material path. Bloom, projected
gobos, cubemap reflections, and spotlight shadows remain disabled. Gamma stays
adjustable.

**Hint Text Size** in Options offers Small, Medium, and Large. Vita defaults to
Medium; other platforms keep the original Small default. Performance varies by
level and Custom Story, and a locked frame rate is not guaranteed. Vita3K is
useful for compatibility testing but cannot accurately predict Vita
performance.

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

Creating a profile opens the native Vita system keyboard (IME) for its name.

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
build/vita/amnesia/game/Amnesia-Vita-01.50.vpk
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
