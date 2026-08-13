# Amnesia: The Dark Descent / HPL2

This fork contains the Amnesia game and HPL2 engine source. Its Linux game
build supports a native SDL2 Wayland window, a direct Vulkan 1.3 renderer, and
the original OpenGL renderer as a fallback. The game UI also keeps important
HUD and menu content inside a centered 16:9 safe area on 32:9 and wider
displays, while the 3D camera remains vertical-FOV Hor+.

The native Wayland/Vulkan, fullscreen, gameplay, and ultrawide paths have been
tested at 5120x1440 (32:9).

The Vulkan backend translates the shipped GLSL 1.20 shaders to SPIR-V at
runtime. It is a native HPL2 backend: it does not use Zink, DXVK, Wine, or an
OpenGL context.

At aspect ratios wider than 21:9, a default-on horizontal projection correction
gently reduces rectilinear edge magnification. It is a center-preserving,
radius-weighted blend toward an endpoint-normalized generalized Panini mapping:
the center scale and original field of view stay unchanged, the image edges
remain in range, and vertical coordinates are never warped. It eases in through
32:9, applies only to the 3D map viewport, and leaves screen-space HUD/menu UI
and captured inventory background UI alone. Exact center scale preserves the
viewmodel's center framing. The controls are attributes on the `Graphics`
element in `main_settings.cfg`, for example:

```xml
<Graphics UltrawideProjection="true"
          UltrawideProjectionStrength="1.0" />
```

Projection strength ranges from `0` to `1`. Setting `UltrawideProjection` to
`false` restores the original rectilinear projection. On exceptionally wide
or scripted camera projections, the correction automatically tapers before its
outer horizontal scale could fall below 65 percent.
`Graphics/MaxHorizontalFOV` remains an optional legacy-style horizontal FOV
cap. It defaults to `0`; a positive value such as `120` reduces edge distortion
by zooming the center, so it should normally remain disabled when the nonlinear
correction is active. Authored camera zoom and FOV effects remain intact.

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

To build only the original bundled-SDL/OpenGL path:

```sh
cmake -S amnesia/src -B build-opengl \
  -DCMAKE_BUILD_TYPE=Release \
  -DUSE_SDL2=ON \
  -DHPL2_USE_SYSTEM_SDL2=OFF \
  -DHPL2_ENABLE_VULKAN=OFF
cmake --build build-opengl --target Amnesia --parallel
```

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

## License

All code is under the GNU General Public License version 3. See `LICENSE`.
