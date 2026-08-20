# Windows

The Windows port targets 64-bit Windows and uses native Vulkan by default. The
original OpenGL renderer remains available as a fallback. The reproducible
build currently uses MinGW-w64 in a Linux-hosted container; a native Visual
Studio build is not part of the maintained release process.

The port is still experimental and has not been tested through the complete
campaign on a broad range of Windows systems.

## Run a release package

You need a legal *Amnesia: The Dark Descent* installation. Only the Steam data
has been tested. Its root directory contains:

```text
Amnesia The Dark Descent/
├── resources.cfg
├── config/
│   └── main_init.cfg
└── ...
```

Keep `Amnesia.exe` and all DLLs from the release archive together. Either copy
the complete release package into the retail root, or leave it elsewhere and
launch it with the retail root as the working directory:

```powershell
$Retail = "C:\Program Files (x86)\Steam\steamapps\common\Amnesia The Dark Descent"
Set-Location $Retail
& "C:\Games\HPL2-Handyman\Amnesia.exe" -cwd
```

For a shortcut, set **Start in** to the retail root and add `-cwd` to the
target arguments. Do not copy only `Amnesia.exe`; the DLLs shipped beside it
are part of the package.

A Vulkan 1.3-capable driver is required for the default renderer. To try the
OpenGL fallback, set `HPL2_RENDERER=opengl` before starting the game:

```powershell
$env:HPL2_RENDERER = "opengl"
& "C:\Games\HPL2-Handyman\Amnesia.exe" -cwd
```

## Build a release package

### Host dependencies

- A Linux x86-64 host with Podman available on `PATH`.
- Git, a POSIX shell, `unzip`, and enough free space for the container image
  and build tree.
- Network access on the first build. The container downloads its base image
  and pinned Shaderc, DevIL, Newton, and AngelScript sources.
- The repository's `HPL2/dependencies.zip` archive.

Extract the legacy source and headers once from the repository root:

```sh
unzip -qo HPL2/dependencies.zip -d HPL2
```

Then run the release wrapper:

```sh
./amnesia/src/BuildScripts/build-windows-x64.sh
```

The script builds with `CMAKE_BUILD_TYPE=Release`, enables the native Vulkan
backend, disables the legacy launcher and editor tools, and writes the complete
runtime package to:

```text
build-windows-x64/package/
```

The package contains `Amnesia.exe`, its non-system runtime DLLs, and a runtime
manifest. It deliberately contains no retail game data. Preserve the package
layout when archiving it for a release.

The legacy graphical launcher is not included in this build. Configure the
game with its in-game Options menus.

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
