# PS Vita package and data layout

The VPK is an engine-only package. It must not contain copyrighted Amnesia
retail data. Players supply their own legally-owned PC installation as a
separate directory on the memory card.

## Package identity

- App name: `Amnesia: The Dark Descent`
- Title ID: `AMNE00001`
- Package version: `01.00`
- LiveArea icon source: `sce_sys/icon0.png` (128x128, opaque PNG)

The VPK contains the engine, metadata, license/source notices, and its complete
validated shader catalog. Retail game data never belongs in the VPK.

## Shader catalog

Release contains a complete validated 13-program, 26-stage shader catalog. An
optional cache under `ux0:data/Amnesia/gxm-shader-cache-v1` may override a
matching bundled entry. Invalid or absent overrides use the packaged copy; if
neither validates, startup reports a package-integrity error. No external
module is required.

## Memory-card layout

All paths use Vita device-path spelling: there is no slash after `ux0:`.

```text
ux0:data/Amnesia/
├── gxm-shader-cache-v1/          # optional validated writable override/cache
├── game/
│   ├── resources.cfg
│   ├── materials.cfg
│   ├── config/
│   │   └── main_init.cfg
│   ├── custom_stories/          # stories shipped in the retail data
│   └── ...                      # the remaining retail data
├── Main/                        # settings, profiles, and save games
├── local_resources/
│   └── custom_stories/
│       └── My Story/
│           └── custom_story_settings.cfg
└── debug/                       # logs and crash breadcrumbs
```

`resources.cfg` and `config/main_init.cfg` may be directly below `game` as
shown. The runtime also accepts exactly one complete Steam game folder directly
beneath `game`, for example
`game/Amnesia The Dark Descent/resources.cfg`. It fails closed if both forms or
multiple complete wrappers are present. The game reads built-in stories from
the selected retail root's `custom_stories` and user-sideloaded stories from
`local_resources/custom_stories`; user resources augment or override their
retail equivalents.

The Vita port deliberately has no Android-style ZIP/TAR importer. Transfer the
already-extracted Steam directory with VitaShell; desktop validation is
available as an optional preflight check.

## Copying retail data

No staging or conversion step is required. Install
`Amnesia-Vita-01.00.vpk`, create `ux0:data/Amnesia/game`, and use VitaShell USB
or FTP to transfer either:

- the contents of the Steam `Amnesia The Dark Descent` directory directly into
  `game`; or
- that complete directory itself into `game`.

On first launch the selected path is validated, normalized for the engine, and
written to the log; retail files are not rewritten. Exactly one candidate must
contain representative complete retail files. This permits a straight Steam
folder transfer without making a second multi-gigabyte copy on the Vita.

## Optional desktop validation

The host staging tool accepts either the retail root itself or one immediate
wrapper containing exactly one retail root. It checks representative files and
config markers, exact filename case, links and special files, portable-name
collisions, and the engine's 255-byte Vita runtime-path limit.

From the repository root:

```sh
python3 amnesia/src/BuildScripts/stage-vita-data.py validate \
  "/path/to/SteamLibrary/steamapps/common/Amnesia The Dark Descent"
```

The optional `stage` subcommand is still useful when a user wants a separate,
prevalidated canonical copy. It only validates and copies; it does not patch,
convert, rename, or otherwise modify retail file contents. Its destination must
not already exist, so it never merges with or overwrites an old staging tree.

The retail tree is case-sensitive at runtime even if the staging computer is
not. Do not rename resources. Symlinks, junctions, case-only duplicates,
Unicode-normalization duplicates, FIFOs/devices, and paths longer than the
runtime buffer are rejected rather than copied.

## Graphics defaults

The Vita uses one hardware-tuned policy, reapplied at every launch so copied
desktop settings cannot enable incompatible paths. The Graphics tab exposes
only Gamma. The 3D scene renders at 360x204, while menus, text, touch
coordinates, and final output remain 960x544. The policy uses one direct light,
reduced-size textures, the diffuse/emissive material path, V-sync, and a 60 FPS
ceiling. These are port defaults rather than player presets.

Renderer features, automated coverage, and remaining physical-hardware
validation are summarized in
[the Vita guide](../../../../../docs/VITA.md).

## Default controls

- Left stick: move; right stick: look.
- Cross: jump and accept in menus.
- Circle: crouch; cancel in menus.
- Square: attack/throw.
- Triangle: lantern.
- L: run; in paged menus, previous page.
- R: use/pick up. Tap again to release. While holding a grabbed object, hold R
  for about 0.23 seconds and use the right stick to rotate it. Doors, levers,
  wheels, sliders, and pushed objects remain active for as long as R is held.
- Start: pause/cancel.
- Select: inventory.
- D-pad left/right: recent text/quest log.
- D-pad up/down: move a held object farther away/closer.

The front touchscreen works in menus and inventory. During play, the only
front-touch HUD target is the Journal notification at the upper left. The rear
touchpad leans left or right by default; Input Options can switch leaning to
motion tilt. Rear touch never generates a menu click.

### PS TV controls

PS TV is detected at runtime and uses the external controller profile. Cross,
Circle, Start, Select, the sticks, and D-pad retain the roles listed above.
The remaining gameplay actions are mapped as follows:

- Triangle: Journal.
- Square: lantern.
- L1: attack/throw.
- R1: use/pick up.
- L2: run.
- R2: lean.
- L3: toggle the crosshair.
- R3: rotate a held object.

Touch and motion input are disabled on PS TV. The gameplay-only native
controller supplement preserves the independent shoulder, trigger, and stick
button inputs without changing SDL's menu and text-input behavior.

## Installing a custom story

Extract each user story on a desktop and copy its directory to:

```text
ux0:data/Amnesia/local_resources/custom_stories/<Story Name>/
```

`custom_story_settings.cfg` must be directly inside `<Story Name>`, must be
valid XML with a `Main` section, and its referenced start map must be present.
Preserve the names from the extracted archive. A unique case-only mismatch in
`MapsFolder` or `StartMap` is resolved automatically, while ambiguous
case-colliding paths are rejected. The retail no-link, no-collision, and
path-length rules still apply. Archives are not opened by the Vita game.

## Debug-build diagnostics

Both Release and Debug Preview builds write the normal engine log:

```text
ux0:data/Amnesia/debug/hpl.log
```

The normal log is flushed so a failed startup can be diagnosed. Per-update
logging (`hpl_update.log`) is forcibly disabled because its constant I/O is
inappropriate for the Vita. Debug Preview builds also show a native
FPS/frame-time overlay and can write:

```text
ux0:data/Amnesia/debug/input_snapshot.txt
```

To capture the current controller, front/rear touch, lean-mode, and interaction
latch state, hold D-pad Up first and then press Select. The chord is consumed so
it cannot open the inventory. One bounded snapshot is written per chord
activation to `input_snapshot.txt`; release both buttons before taking another.

For a crash report, copy the entire `ux0:data/Amnesia/debug/` directory before
launching the game again. Also copy any Sony core dump matching
`ux0:data/*.psp2dmp`; it can be decoded on the build host with the matching
unstripped ELF and `vita-parse-core`/GDB. Release VPKs retain ordinary bounded
`hpl.log` output but compile out the FPS overlay and snapshot chord.

## Open-source release set

The VPK is distributed with license notices and a matching Corresponding Source
archive/relink recipe. Keep the VPK, source archive, and `SHA256SUMS` together.
Neither the source release nor the VPK includes retail Amnesia assets.
