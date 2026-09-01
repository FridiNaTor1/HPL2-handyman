# Vita DevLink diagnostics

DevLink is a developer-only hardware profiling path for the Vita diagnostics
build. It sends compact telemetry and the live game log to a local PC, supports
one screenshot at a time, and can hand a validated replacement VPK to a
separate updater application. Normal Release builds do not compile or package
DevLink.

## Build and install

Diagnostics builds require the development PC's LAN IPv4 address. Replace the
documentation-only address below with the address reachable from the Vita:

```text
192.0.2.10:27312
```

The PC must own that address on a network reachable by the Vita. From the
repository root, build the diagnostics VPK with a dedicated build directory:

```sh
export VITASDK=/absolute/path/to/vitasdk
export PATH="$VITASDK/bin:$PATH"

HPL2_VITA_BUILD_VARIANT=diagnostics \
HPL2_VITA_DEVLINK_HOST=192.0.2.10 \
VITA_BUILD_DIR="$PWD/build/vita-preview" \
  amnesia/src/BuildScripts/build-vita.sh
```

This produces:

```text
build/vita-preview/amnesia/game/Amnesia-Vita-Debug-Preview.vpk
build/vita-preview/devlink-token.txt
build/vita-preview/dev-updater/Amnesia-Vita-Dev-Updater.vpk
```

The generated token is compiled into that diagnostics VPK and reused by later
builds in the same directory. Keep the token private and use the matching file
when running the PC companion. Removing the build directory creates a new
token, so the rebuilt VPK must then be reinstalled. If the PC address changes,
set `HPL2_VITA_DEVLINK_HOST` while building and pass the same address to the
companion with `--host`.

Install both `Amnesia-Vita-Debug-Preview.vpk` and
`dev-updater/Amnesia-Vita-Dev-Updater.vpk` on the development Vita.
The updater has title ID `AMNEDV001`, uses private package-promotion APIs, and
must remain a separate developer tool. It is needed only for the `deploy`
command; telemetry, logs, screenshots, and map loads work without it.

## Run the PC companion

Start the companion before launching the diagnostics build on the Vita:

```sh
python3 amnesia/src/BuildScripts/vita-devlink.py serve \
  --token-file "$PWD/build/vita-preview/devlink-token.txt" \
  --output "$PWD/build/vita-devlink"
```

By default the listener binds to `0.0.0.0:27312` (all local IPv4 interfaces),
waits for the Vita to connect, and checks the token from the matching build.
Use `--host` to restrict the listener to one local interface. Allow local TCP
port 27312 through the PC firewall if necessary. Do not expose or port-forward
this unencrypted developer protocol to the internet.

Once connected, the prompt accepts:

- `shot` — capture and transfer one PNG of the next presented frame.
- `stage /absolute/path/to/build.vpk` — validate and transfer an update, but do
  not install it.
- `deploy /absolute/path/to/build.vpk` — stage the update and ask SceShell to
  open `AMNEDV001`. On a real Vita, the user must confirm closing Amnesia before
  the updater can start. After installation, the updater requests a return to
  Amnesia using the URI path proven on hardware.
- `loadmap MAP` — queue a campaign map load on the main thread.
- `freshmap MAP` — load a campaign map through the fixed `VitaDevLink`
  diagnostics profile and its configured initial player start.
- `setview X Y Z YAW PITCH [ROLL FOV]` — place the player's feet and camera
  orientation on the main thread. Angles and FOV are in radians. Roll and FOV
  must either both be present or both be omitted.
- `physics 30` / `physics 60` — switch only the active map's Newton solver
  between the experimental 30 Hz A/B cadence and the default 60 Hz cadence.
  Gameplay, input, camera, and character updates remain at 60 Hz. A newly
  loaded map always starts at the default 60 Hz cadence.
- `vsync on` / `vsync off` — diagnostics-only A/B for the display callback's
  VBlank wait. Both states keep `SCE_DISPLAY_SETBUF_NEXTFRAME` and leave the
  independent engine frame-cap state unchanged; this isolates display-queue
  backpressure without enabling immediate/tearing presentation. A fresh launch
  restores VSync and the frame cap to `on`.
- `framecap on` / `framecap off` — independently enable or disable the
  diagnostics-only 30 FPS render-start ceiling and its pacing sleeps. Fixed-rate
  game logic remains at 60 Hz. Use this with a fixed view for raw GPU A/B
  measurements; a fresh launch restores the production-equivalent capped state.
- `translucent on` / `translucent off` — draw or suppress the complete
  translucent-object pass. The render list is still built and telemetry keeps
  its candidate count, isolating particle/glass/halo submission and overdraw.
- `gui on` / `gui off` — draw or suppress native-resolution GUI batches while
  leaving the 3D scene resolve active. Input and game state continue normally,
  so use DevLink to turn the GUI back on when the menus are invisible.
- `directlight on` / `directlight off` — enable or suppress the forward
  fragment shader's selected direct-light evaluation. Box-light and omitted
  point-light ambient remain active, as do CPU light-list construction and
  per-object selection, so this specifically measures direct-light fragment
  cost rather than changing the renderer's CPU workload.
- `lightmath on` / `lightmath off` — select a diagnostics-only, math-equivalent
  base-solid fragment program that reuses squared light distance instead of
  reconstructing distance and then calculating it again for radial falloff.
  It affects only ordinary solid draws with a selected direct light; decals,
  shadows, gobos, reflections, emission-only draws, and ambient remain on their
  existing paths. A fresh launch restores `off`. If the native diagnostic
  shader is absent, `render_ab.fast_light_math_available` remains `false` and
  the main thread rejects the enable request.
- `lod on` / `lod off` — enable or disable the first selective presentation-LOD
  experiment. It is off after every launch. Only static render-list decals and
  particle emitters without an authored distance fade are eligible; ordinary
  solids, interactables, collision, physics, scripts, and particle simulation
  remain unchanged. Invalid bounds or projection data fail open and draw.
- `compositegamma on` / `compositegamma off` — apply the configured gamma in
  the existing final scene composite or force that shader's existing identity
  branch. The same 960x544 bilinear upscale, scene sample and display write
  remain active, as do distortion, image trails, radial blur, and sepia. The
  off state intentionally changes scene brightness unless gamma is 1.0; it
  does not change or persist the user's configured gamma. A fresh launch
  restores `on`.
- `compositeprobe on` / `compositeprobe off` — enable an intrusive attribution
  probe around the final display composite. The renderer synchronizes once
  after submitting all offscreen work and once after submitting the composite,
  adding two GXM scenes. `renderer_us.composite_pre_fence` measures the first
  synchronization and `renderer_us.composite_fence` is a conservative upper
  bound for the composite plus the scene boundary. Use it only for fixed-view
  measurements; a fresh launch restores `off`.
- `restart` — request a same-build `app0:/eboot.bin` restart; this does not
  install a new build. Treat it as experimental on hardware: if the firmware
  returns to LiveArea instead, launch Amnesia normally.
- `status` — print the most recently received telemetry sample.
- `quit` — close the PC companion.

`deploy` is not unattended on a real Vita. `ACCEPTED APPLY` means only that
Amnesia accepted the launch request; it does not prove that SceShell opened the
updater or that installation completed. Use `stage` while nobody is available
at the Vita, and issue `deploy` only when someone can accept the system prompt.
The updater log and the next DevLink build stamp provide post-confirmation
evidence of the result.

`setview` is a one-shot placement, not a simulation freeze. Normal physics,
input, scripted look-at, and projection effects continue afterward. Check the
next valid `view` telemetry sample to confirm the applied pose, and issue the
command only after startup cinematics when measuring a static view.

The output directory contains `telemetry.jsonl`, `hpl-live.log`, and numbered
`screenshot-*.png` files. A requested screenshot synchronizes one frame and
reads a half-resolution RGB image; the PC performs PNG encoding. Every current
telemetry record labels the active solver cadence as `newton_hz` and the
independent render-ceiling state as `frame_cap`; `status` prints both fields so
capped/uncapped and 30 Hz/60 Hz samples remain distinguishable. The GXM
synchronization may still cause a visible one-frame hitch. It is an on-demand
diagnostic, not video streaming.

## Telemetry meaning

The Vita publishes telemetry about once per second:

- `fps` and `frame_ms` are the current published frame sample.
- `frame_cap` reports whether the diagnostics build's 30 FPS render-start
  ceiling is active. `false` removes that ceiling and its pacing sleeps but
  leaves fixed-rate logic at 60 Hz.
- `average_fps` and `max_frame_ms` cover the most recent measurement window,
  normally at least 0.75 seconds.
- `one_percent_low_fps` is derived from the slowest one percent of a bounded
  recent history: at most 600 frames and approximately 10 seconds.
- `gxm_arena_wait_ms` and `gxm_display_queue_wait_ms` distinguish waiting for
  a reusable GPU transient buffer from waiting for the display queue.
- `gxm_scenes`, `gxm_live_textures`, and `gxm_live_meshes` provide bounded
  renderer context for the sample.
- `screen_effects` reports the active flags and current amounts for radial
  blur, insanity wave/zoom distortion, sepia, and image trail. Its history
  fields distinguish a requested trail whose persistent texture still needs
  initialization from history that is ready for the final composite. Pair this
  object with `render_ab.effects_composite` when attributing an effects-event
  slowdown.
- `render_ab` reports the compiled internal scene dimensions, the applied
  translucent/GUI/direct-light/fast-light-math/selective-LOD/composite states,
  and
  submitted-or-suppressed context for each switch. The `lod_decal_*` and
  `lod_particle_*` fields report eligible candidates, fallback-fade decisions,
  and culled draws for the most recently rendered view. Command
  acknowledgements only mean a request was accepted;
  compare this telemetry object before recording an A/B result to confirm that
  the main render thread applied it. `fast_light_math_available` confirms that
  the alternate native program linked, while `fast_light_math_objects` counts
  its ordinary directly-lit solid draws in the most recent view.
  `composite_active` confirms that a final composite was submitted for the
  latest frame, while `effects_composite` distinguishes the ordinary
  one-sample program from the fused effects program. Translucent, GUI,
  direct-light, and composite gamma start `on`; fast-light-math, selective LOD,
  and the composite probe start `off`. These controls are absent from normal
  Release builds.
- Selective LOD measures projected bounding-sphere diameter in internal scene
  pixels. Decals cull at 1.0 px and reach full opacity at 4.0 px, with a 0.75 px
  re-entry hysteresis; decals with a radius of at least 1.5 world units are
  exempt. Eligible unauthored particle emitters cull at 1.5 px and reach full
  opacity at 6.0 px, with a 1.0 px re-entry hysteresis. The renderer pairs its
  pointer-keyed history with each renderable's lifetime ID, clears it on map or
  toggle changes, and prunes entries untouched for 120 render frames.
- `clocks_mhz` reports the active ARM, bus, GPU, and GPU-crossbar frequencies,
  so measurements are not mistaken for results from a different clock policy.
- `cpu[0..3]` is the busy-time estimate for each system core since the previous
  sample. `thread_switches`, `active_cpu_mask`, and the current map are included
  as supporting context.
- `view.valid` indicates whether a gameplay view was published on the main
  thread. A valid view includes `player_feet` and `camera` XYZ arrays plus
  `yaw`, `pitch`, `fov`, and `roll`, all in world units/radians. Its
  `player_feet`, `yaw`, and `pitch` values can be copied directly into
  `setview`; append `roll` and `fov` when projection matching is important.
- `script_debug` reports the fixed diagnostics profile's current
  `Debug/ScriptDebugOn` state. `freshmap` forces it off before starting the
  campaign map; regular loads still report the active value because startup
  scripts can deliberately behave differently when it is enabled.

The CPU field is deliberately labeled `cpu_scope: system_busy_estimate`. It
includes other system work and is not a game-process-only percentage. Its
accuracy, active-core behavior, and overhead still require validation on
physical hardware; Vita3K data is useful for protocol testing but should not be
treated as real Vita performance data.

## Update boundaries

DevLink does not provide continuous remote input, arbitrary file access, a
shell, a general game console, or an arbitrary application launcher. Map loads
accept only a bounded relative campaign `.map` path; they reject absolute
paths, `..`, backslashes, colons, and control characters. `setview` accepts
only five or seven finite decimal values. Position is bounded to ±10000 world
units, yaw and roll to ±4π, pitch to the player's ±70-degree limit, and FOV to
0.1–3 radians. Both map loads and view placement are queued for the game main
thread.
The Vita initiates the outbound connection. The current token gate is an
unencrypted trusted-LAN safeguard, not internet-grade mutual authentication;
do not run it on an untrusted or exposed network. The update path accepts only a
bounded VPK for title ID `AMNE00001`, converts it to a strict archive on the PC,
verifies its size and CRC during transfer, and stores it at the fixed path
`ux0:data/Amnesia/devlink/update.tar.ready`.

The separately installed updater extracts into its private fixed staging area,
rejects unsafe archive entries and title mismatches, and removes the ready
archive only after successful package promotion. On failure it keeps the ready
archive for diagnosis and records details in
`ux0:data/Amnesia/devlink/updater.log`. The game-side connection log is
`ux0:data/Amnesia/devlink/devlink.log`. SceShell's real-hardware confirmation is
an operating-system boundary; this developer path does not bypass it.

This mechanism is intentionally absent when `HPL2_VITA_BUILD_VARIANT=release`.
Do not distribute the diagnostics VPK, its token, or the updater as the normal
game release.
