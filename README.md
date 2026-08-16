# Amnesia: The Dark Descent / HPL2

This fork contains the Amnesia game and HPL2 engine source. Its Linux game
build supports a native SDL2 Wayland window, a direct Vulkan 1.3 renderer, and
the original OpenGL renderer as a fallback. The game UI also keeps important
HUD and menu content inside a centered 16:9 safe area on 32:9 and wider
displays, while the 3D camera remains vertical-FOV Hor+.

The native Wayland/Vulkan, fullscreen, gameplay, and ultrawide paths have been
tested at 5120x1440 (32:9).

Image-only startup logos retain their native aspect ratio on wide displays and
are centered with black letterboxing instead of being stretched or cropped.

The Vulkan backend translates the shipped GLSL 1.20 shaders to SPIR-V at
runtime. It is a native HPL2 backend: it does not use Zink, DXVK, Wine, or an
OpenGL context.

Vulkan applies the game's `0.30`-`2.00` gamma setting in a final presentation
pass, since native Wayland does not provide the per-window hardware gamma ramp
used by the legacy OpenGL path. A gamma value of `1.00` remains neutral.

The default 3D projection is strict rectilinear vertical-FOV Hor+. This keeps
the authored center framing and complete vertical field of view, but—as with
all very wide rectilinear views—objects grow as they approach the sides.

An optional standard two-dimensional Panini projection can trade some center
field of view for lower edge magnification. It eases in above 21:9 and reaches
distance `d=0.1` at 32:9 with full strength. Without FOV compensation, at 32:9
and the authored 70-degree vertical FOV this produces about 1.153x center zoom
(about 15.3 percent; an effective center vertical FOV of about 62.54 degrees).
Horizontal and vertical sampling are corrected together, and source
coordinates remain within the rendered image. It applies only to the 3D map
viewport, leaving screen-space HUD/menu UI, the main-menu background camera,
and captured inventory background UI alone. Enable it explicitly with
attributes on the `Graphics` element in `main_settings.cfg`, for example:

```xml
<Graphics UltrawideProjection="true"
          UltrawideProjectionStrength="1.0"
          UltrawideFOVCompensation="0.5" />
```

Projection strength ranges from `0` to `1`. `UltrawideProjection` defaults to
`false`; omitting it therefore retains strict rectilinear Hor+. When the
projection is enabled, the gameplay camera automatically widens in proportion
to the active Panini correction and the display aspect ratio. The calculation
uses the aspect ratio rather than absolute pixel dimensions, so equivalent
32:9 resolutions receive the same field of view.

`UltrawideFOVCompensation` controls how much of the Panini center zoom is
recovered in perspective tangent space and defaults to `0.5`. At 32:9, full
projection strength, and an authored 70-degree vertical FOV, the default
renders about 74.97 degrees and presents an effective center FOV of about
66.35 degrees. A value of `0` leaves the render camera at 70 degrees and the
effective center FOV at about 62.54 degrees. A value of `1` fully restores the
70-degree center scale, but requires rendering about 79.81 degrees; this also
shows more vertically near the sides and makes the lantern and other world
viewmodels smaller. Values are clamped to the `0`-`1` range. The adjustment is
an exact no-op through 21:9, when Panini is disabled, or when projection
strength is zero, and it follows the same smooth aspect-ratio ramp as the
projection itself.

On exceptionally wide or scripted camera projections, the optional correction
automatically tapers before its outer horizontal scale could fall below 65
percent.

`Graphics/MaxHorizontalFOV` remains an optional legacy-style horizontal FOV
cap. It defaults to `0`; a positive value such as `120` zooms and crops the
view, so it should normally remain disabled. Authored camera zoom and FOV
effects remain intact.

## Linux prerequisites

- CMake 3.16 or newer and a C/C++ toolchain
- SDL2 2.0.16 or newer with Wayland support
- Vulkan 1.3 headers, loader, and a Vulkan 1.3 driver
- shaderc development files (`pkg-config shaderc` must work)
- OpenGL and GLU development files for the fallback renderer
- zlib and the X11/font development libraries used by the legacy launcher

The repository archive supplies the remaining legacy libraries. Extract it
from inside `HPL2`, so its top-level `dependencies/` directory lands in the
right place:

```sh
cd HPL2
unzip dependencies.zip
cd ..
```

FBX is disabled in this fork and is not a build prerequisite.

## Build

On a distribution where GLU is installed normally:

```sh
cmake -S amnesia/src -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DUSE_SDL2=ON \
  -DHPL2_USE_SYSTEM_SDL2=ON \
  -DHPL2_ENABLE_VULKAN=ON
cmake --build build --target GameRelease --parallel
```

The shader-translation regression test is available as a separate target:

```sh
cmake --build build --target VulkanShaderTranslatorTest --parallel
./build/VulkanShaderTranslatorTest.bin.x86_64
```

If GLU lives in a private prefix, add that prefix to configuration, for
example:

```sh
cmake -S amnesia/src -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/path/to/glu-prefix/usr \
  -DUSE_SDL2=ON \
  -DHPL2_USE_SYSTEM_SDL2=ON \
  -DHPL2_ENABLE_VULKAN=ON
```

The game executable is `build/Amnesia.bin.x86_64`. `GameRelease` also builds
the old FLTK launcher; the launcher itself remains X11-based, so a pure
Wayland session can build or run the `Amnesia` target directly.

The game registers its own SDL window icon and Linux application id. Install
the matching desktop entry and hicolor icon into a standard prefix so Wayland
compositors and taskbars can associate the running window with Amnesia:

```sh
cmake --install build --prefix ~/.local
```

The desktop entry is association-only (hidden from application launchers),
because the game still needs to be started with the retail data directory as
its working directory.

To build only the original bundled-SDL/OpenGL path:

```sh
cmake -S amnesia/src -B build-opengl \
  -DCMAKE_BUILD_TYPE=Release \
  -DUSE_SDL2=ON \
  -DHPL2_USE_SYSTEM_SDL2=OFF \
  -DHPL2_ENABLE_VULKAN=OFF
cmake --build build-opengl --target Amnesia --parallel
```

## Windows x64 cross-build from Linux

Install Podman, make sure it is available on `PATH`, and make sure it can
download container images. Then run:

```sh
./amnesia/src/BuildScripts/build-windows-x64.sh
```

The pinned Fedora/MinGW-w64 container builds a 64-bit Windows executable with
the Vulkan backend enabled and bundles its non-system DLLs in
`build-windows-x64/package/`. The first run downloads and builds shaderc and
the legacy dependencies; later container builds reuse Podman's cache. Retail
game data is not copied into the package.

The packaging step rejects anything other than an x86-64 PE executable. It can
also be checked from the host, and tested with Wine from the retail data
directory:

```sh
file build-windows-x64/package/Amnesia.exe
cd "/path/to/Amnesia The Dark Descent"
wine64 /path/to/HPL2-handyman/build-windows-x64/package/Amnesia.exe -cwd
```

The `wine64` command above assumes a standalone Wine installation. On SteamOS,
the packaged executable can instead be added to Steam as a non-Steam game and
launched with Proton.

## Linux ARM64 cross-build

Install Podman, make sure it is available on `PATH`, and make sure it can
download container images. Then run:

```sh
./amnesia/src/BuildScripts/build-linux-arm64.sh
```

The pinned Debian container cross-compiles the game for 64-bit ARM Linux with
the Vulkan backend enabled. Debian supplies the ARM64 SDL2, OpenAL, Vorbis,
Theora, DevIL, OpenGL, and Vulkan development packages. The container builds
Shaderc 2025.4 and its Khronos dependencies from pinned source revisions as a
static `shaderc_combined` library, builds the pinned Newton and AngelScript
sources, and packages the result in `build-linux-arm64/package/`. Retail game
data is not copied into the package.

The build runs the Vulkan shader-translation test and an AngelScript
CDECL/THISCALL, string, array, and module-reload test under AArch64 emulation.
Packaging rejects non-AArch64 ELF files, verifies the game through the ARM64
dynamic loader, recursively closes its non-system shared-library imports, and
writes SHA-256, ELF, and import-closure manifests beside the executable.

On an ARM64 Linux system with a Vulkan 1.3 driver, run the packaged game from
the retail data directory:

```sh
cd "/path/to/Amnesia The Dark Descent"
SDL_VIDEODRIVER=wayland HPL2_RENDERER=vulkan \
  /path/to/HPL2-handyman/build-linux-arm64/package/Amnesia.bin.aarch64 -cwd
```

## Android ARM64 build and retail-data import

The Android preview targets Android 13 (API 33) or newer and requires a Vulkan
1.3 device. Build the default ARM64 debug APK with:

```sh
./amnesia/src/BuildScripts/build-android.sh
```

The resulting APK is written to
`build/android/Amnesia-debug-arm64-v8a.apk`. An x86-64 emulator build is also
available by setting `HPL2_ANDROID_ABIS=x86_64`. The containerized build pins
the Android toolchain and verifies downloaded source archives; its first run
downloads those public build dependencies.

The APK contains the open-source engine and its native libraries, but no retail
Amnesia assets. On first launch, the app explains what is missing and displays
an **Import Game Data** button. Create a ZIP, TAR, TAR.GZ, or TGZ archive of a
legally installed *Amnesia: The Dark Descent* Steam folder, copy that archive
to the phone, and select it with Android's system document picker. A normal
`steamapps/common/...` directory wrapper is allowed.

The launcher locates and validates the complete retail data inside the
archive, extracts it into app-private staging storage with visible progress,
and atomically activates it only after validation succeeds. A failed import
cannot partially replace a working installation. The selected source archive
is never modified, its access grant is released after import, and the app
requests neither broad storage nor network permission. This is normally a
one-time operation; later launches go directly to the game. Ensure the device
has enough temporary free space for the archive and extracted retail data.
For strict ZIP metadata and link validation, select an archive from a local,
seekable document provider rather than a streaming-only cloud provider.

Custom Stories can also be installed without a file manager. Open **Custom
Stories**, choose **Import Custom Story**, and select one ZIP, TAR, TAR.GZ, or
TGZ archive. The importer accepts exactly one story per archive, verifies its
`custom_story_settings.cfg` and declared start map, rejects unsafe paths,
links, special files, duplicate entries, and oversized archives, then installs
it without overwriting an existing story. Linux provides the same button using
the game's native file picker.

For development, a debuggable APK and retail installation can be installed and
copied directly over adb:

```sh
./amnesia/src/BuildScripts/deploy-android.sh \
  "/path/to/Amnesia The Dark Descent"
```

The game and importer remain landscape-only while allowing the device to flip
between both landscape orientations. Release APKs produced with
`HPL2_ANDROID_VARIANT=release` are unsigned and must be signed before use or
distribution.

Android installs apply a high-quality visual baseline once, including to
settings files created by earlier preview builds. Later user changes are left
untouched. The deferred 3D scene starts at 75% of the drawable width and height,
then scales to the native display before drawing native-size post-effects and
interface elements. The game adjusts that 3D scale slowly from `0.5` to `1.0`
to target 60 FPS while leaving the authored texture, shadow, and SSAO settings
at high quality. Render targets are allocated once at the maximum configured
scale; runtime changes alter only the logical viewport and do not recreate GPU
resources. Legacy parallax mapping remains configurable but is disabled in the
Android baseline for Vulkan driver compatibility.

The startup preference is `Graphics/RenderScale` in `main_settings.cfg`.
Runtime adaptation deliberately does not overwrite it. Dynamic resolution is
configured by `Graphics/DynamicResolutionEnabled`,
`Graphics/DynamicResolutionTargetFPS`, `Graphics/DynamicResolutionMinimumScale`,
and `Graphics/DynamicResolutionMaximumScale`; defaults are `true`, `60`, `0.5`,
and `1.0`. Target frame rates are clamped to `30`–`120`, and scale limits are
clamped to the supported `0.5`–`1.0` range. Other platforms continue to use
native-resolution 3D rendering.

## Run with the retail data

The process must start in the retail data directory. `-cwd` tells HPL2 to keep
that working directory instead of changing to the executable's directory:

```sh
cd "/path/to/Amnesia The Dark Descent"
SDL_VIDEODRIVER=wayland HPL2_RENDERER=vulkan \
  /path/to/build/Amnesia.bin.x86_64 -cwd
```

Vulkan is the default in a Vulkan-enabled build. Set
`HPL2_RENDERER=opengl` to select the OpenGL fallback. An explicit
`SDL_VIDEODRIVER` is respected; when it is unset in a Wayland session, the
game selects SDL's Wayland driver automatically.

The executable uses `$ORIGIN/lib64` for private runtime libraries. On systems
that do not provide them, place `libGLU.so.1`, `libtheora.so.0`, and
`libIL.so.1` in a `lib64/` directory beside the executable. Do not place the
repository's old SDL library there for a native-Wayland build.

For Vulkan API diagnostics, install the Khronos validation layer and launch
with `HPL2_VULKAN_VALIDATION=1`.

## Live display modes and high refresh rates

Resolution and fullscreen changes in the in-game Graphics options now apply
without restarting. The renderer recreates its swapchain or OpenGL drawable,
depth buffer, G-buffer, and screen-sized post effects together; retained pause
backgrounds are aspect-correctly resampled and the GUI layout is refreshed.
On native Wayland, fullscreen means compositor-managed
desktop fullscreen and therefore uses the current output's native resolution;
choose a listed resolution while windowed to request a smaller drawable.

The Graphics options also include a `60 FPS limit` checkbox. Disable it to let
the engine render at the display or presentation rate. With VSync enabled,
Vulkan uses FIFO presentation, so a 240 Hz output can run at up to 240 frames
per second. With VSync disabled, Vulkan prefers immediate presentation for an
unlocked frame rate, then falls back to mailbox or FIFO if the surface does not
support it. The effective presentation mode is written to `hpl.log`; a Wayland
compositor may still impose its own pacing policy.

Temporal image-trail effects retain their authored 60 Hz decay at unlocked
render rates, so high-refresh presentation does not leave stale scene history
on screen longer than intended.

## Performance options

Release builds omit HPL2's detailed per-update timing instrumentation by
default. Developers who need those counters in an optimized build can restore
them with `-DHPL2_ENABLE_UPDATE_TIMING=ON` when configuring CMake.

Animated meshes cache their last generated bone pose, so rendering faster than
the game's simulation rate does not repeat identical software skinning and
dynamic-buffer uploads. Large CPU-skinned meshes also use a small persistent
worker pool by default; each worker operates only on a disjoint vertex range,
and the render thread waits for that job before uploading the result. Configure
with `-DHPL2_ENABLE_PARALLEL_SKINNING=OFF` to use the serial path. Newton
physics remains single-threaded because HPL2's physics and gameplay callbacks
share state that is not safe to invoke concurrently.

The Vulkan renderer keeps normal frame submissions in flight instead of
waiting for the graphics queue at routine flushes, while retaining explicit
synchronization for readback and resource lifetime operations. Its ultrawide
Panini pass uses an analytic inverse, non-neutral gamma is composited directly
into the swapchain, and Vulkan SSAO uses scalar depth and occlusion render
targets. These changes reduce per-pixel arithmetic, full-screen memory traffic,
and intermediate render-target bandwidth without lowering the selected image
quality.

At 5120x1440, full-resolution 32-sample SSAO is still an intentionally
expensive GPU workload. Reducing SSAO resolution or sample count is the most
direct quality/performance tradeoff at that resolution. Lighter resolutions
and settings can make much better use of high-refresh displays, but disabling
the 60 FPS limit does not guarantee that every scene will reach the monitor's
maximum refresh rate.

## License

All code is under the GNU General Public License version 3. See `LICENSE`.
The Android archive importer also distributes Apache Commons libraries under
the Apache License 2.0; exact versions and the license/NOTICE files packaged
in the APK are listed in
[`amnesia/src/android/THIRD_PARTY_NOTICES.md`](amnesia/src/android/THIRD_PARTY_NOTICES.md).
