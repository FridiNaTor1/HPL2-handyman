# Linux

Linux supports x86-64 and 64-bit ARM. The desktop engine has a native Vulkan
1.3 renderer, an OpenGL fallback, and native SDL2 Wayland support. When run in
a Wayland session without an explicit SDL video-driver override, the game
selects Wayland automatically.

The new renderer, ARM64 build, and display paths are still experimental and
have not been tested through the complete campaign on every driver or desktop.

## Run a release package

You need a legal *Amnesia: The Dark Descent* installation. Only the Steam data
has been tested. The retail root must contain `resources.cfg` and
`config/main_init.cfg`.

Keep the release executable and its neighboring `lib64/` directory together.
Run it with the retail root as the current directory and pass `-cwd`:

```sh
cd "$HOME/.local/share/Steam/steamapps/common/Amnesia The Dark Descent"
/path/to/release/Amnesia.bin.x86_64 -cwd
```

Use `Amnesia.bin.aarch64` for an ARM64 package. If an archive lost the
executable bit, restore it with `chmod +x Amnesia.bin.x86_64` or the matching
ARM64 filename.

Vulkan is selected by default in a Vulkan-enabled build. These overrides are
available for troubleshooting:

```sh
HPL2_RENDERER=opengl /path/to/release/Amnesia.bin.x86_64 -cwd
SDL_VIDEODRIVER=x11 /path/to/release/Amnesia.bin.x86_64 -cwd
```

An explicit `SDL_VIDEODRIVER` is always respected. OpenGL availability and the
libraries included in a particular release package can vary by architecture.

## Build the release package for x86-64

The maintained release path uses a pinned Debian 12 container. It builds the
game in `Release` mode with the launcher and editor tools disabled, builds a
pinned Shaderc combined archive from source, and verifies native Vulkan and
Wayland support in SDL2. Install Podman, extract `HPL2/dependencies.zip`, and
run this from the repository root:

```sh
unzip -qo HPL2/dependencies.zip -d HPL2
./amnesia/src/BuildScripts/build-linux-x64.sh
```

The script runs the engine's host-side regression tests, recursively bundles
non-system shared libraries with origin-relative runpaths, checks the dynamic
loader closure, and reports the maximum GLIBC and GLIBCXX versions required by
the package. It writes:

```text
build-linux-x64/package/
build-linux-x64/Amnesia-Linux-x86_64.tar.xz
build-linux-x64/Amnesia-Linux-x86_64.tar.xz.sha256
```

The package manifests record every included ELF, dependency decision, file
hash, and ABI requirement. The archive contains engine code only and never
contains retail game data. Set `HPL2_BUILD_JOBS` to control build parallelism,
or `HPL2_LINUX_X64_BUILD_DIR` to choose another output directory inside the
repository.

## Build x86-64 natively

### Dependencies

- CMake 3.16 or newer, a C/C++ compiler, Ninja or Make, `pkg-config`, and
  `unzip`.
- SDL2 2.0.16 or newer, built with Wayland support.
- Vulkan 1.3 headers and loader, a Vulkan 1.3-capable driver, and Shaderc
  development files (`pkg-config shaderc` must work).
- OpenGL and GLU development files for the fallback renderer.
- zlib development files.
- The repository's `HPL2/dependencies.zip` archive for the remaining legacy
  libraries and OALWrapper source.

On Debian or Ubuntu, the main host packages are typically:

```sh
sudo apt install build-essential cmake ninja-build pkg-config unzip \
  libsdl2-dev libvulkan-dev libshaderc-dev libgl-dev libglu1-mesa-dev \
  zlib1g-dev
```

Package names differ by distribution. Install a current GPU driver separately.

From the repository root:

```sh
unzip -qo HPL2/dependencies.zip -d HPL2

cmake -S amnesia/src -B build-linux-x64 -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DUSE_SDL2=ON \
  -DHPL2_USE_SYSTEM_SDL2=ON \
  -DHPL2_ENABLE_VULKAN=ON \
  -DHPL2_BUILD_LAUNCHER=OFF \
  -DHPL2_BUILD_TOOLS=OFF

cmake --build build-linux-x64 --target GameRelease --parallel
```

The executable is `build-linux-x64/Amnesia.bin.x86_64`. Disabling the legacy
launcher avoids an unnecessary X11-only UI dependency; all normal settings are
available in game. Editor and viewer targets are also omitted from this
game-only build.

For a direct run from the build tree, the executable must still be able to find
its shared runtime libraries. Most come from the distribution; the legacy
libraries selected from `dependencies.zip` can be placed in its private rpath:

```sh
mkdir -p build-linux-x64/lib64
cp HPL2/dependencies/lib/linux64/libIL.so.1 \
   HPL2/dependencies/lib/linux64/libogg.so.0 \
   HPL2/dependencies/lib/linux64/libopenal.so.1 \
   HPL2/dependencies/lib/linux64/libtheora.so.0 \
   HPL2/dependencies/lib/linux64/libvorbis.so.0 \
   HPL2/dependencies/lib/linux64/libvorbisfile.so.3 \
   build-linux-x64/lib64/
```

`libGLU.so.1` is supplied by the GLU package listed above. A published release
package should be used with its provided `lib64/` directory and manifests
instead of reconstructing that bundle manually.

To validate the runtime shader translation used by Vulkan:

```sh
cmake --build build-linux-x64 --target VulkanShaderTranslatorTest --parallel
./build-linux-x64/VulkanShaderTranslatorTest.bin.x86_64
```

## Cross-build Linux ARM64

The maintained ARM64 path uses a pinned Debian container and bundles the
non-system runtime libraries needed by the result.

Install Podman, extract `HPL2/dependencies.zip` as shown above, and run:

```sh
./amnesia/src/BuildScripts/build-linux-arm64.sh
```

The first run downloads the container image and pinned source dependencies.
The script cross-builds a Release executable, runs the shader and AngelScript
tests under AArch64 emulation, checks its library closure and ABI requirements,
and writes both the package and reproducible archive to:

```text
build-linux-arm64/package/
build-linux-arm64/Amnesia-Linux-aarch64.tar.xz
build-linux-arm64/Amnesia-Linux-aarch64.tar.xz.sha256
```

Keep `Amnesia.bin.aarch64`, `lib64/`, and the package manifests together. The
archive includes the license, launch instructions, checksums, dependency
resolution record, and maximum ABI versions. It contains no retail game data.

## Desktop display options

Resolution and fullscreen changes apply without restarting, and the in-game
**60 FPS limit** can be disabled for high-refresh displays. The standard view
uses vertical-FOV Hor+ behavior. An optional projection correction reduces
edge magnification on very wide monitors; enable it in the `Graphics` element
of `main_settings.cfg`:

```xml
<Graphics UltrawideProjection="true"
          UltrawideProjectionStrength="1.0"
          UltrawideFOVCompensation="0.5" />
```

The strength and FOV-compensation values are clamped to `0`-`1`. The feature
does not alter screen-space menus or HUD elements and is inactive through 21:9.

## Custom Story import

Open **Custom Story** and choose **Import Custom Story**. The native file picker
accepts one story in ZIP, TAR, TAR.GZ, or TGZ form. The importer validates the
archive, its `custom_story_settings.cfg`, and its declared start map before
installing it into the user resource directory.
