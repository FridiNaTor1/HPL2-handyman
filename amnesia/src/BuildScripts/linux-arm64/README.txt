Amnesia: The Dark Descent - Linux ARM64 engine package

This package does not contain the retail game data. You need a legal copy of
Amnesia: The Dark Descent; only the Steam release has been tested so far.

Keep Amnesia.bin.aarch64 and lib64/ together. Start the executable with the
retail game directory as the current directory:

  cd "/path/to/Amnesia The Dark Descent"
  /path/to/this/package/Amnesia.bin.aarch64 -cwd

The native Vulkan renderer is selected by default. To use the OpenGL fallback,
set HPL2_RENDERER=opengl. SDL2 selects native Wayland automatically in a
Wayland session and respects an explicit SDL_VIDEODRIVER override.

runtime-manifest.sha256 verifies the executable and runtime libraries.
package-manifest.sha256 verifies every other distributed package file too.
runtime-imports.txt records bundled versus target-system dependencies, and
runtime-abi.txt reports the package's maximum GLIBC and GLIBCXX requirements.
