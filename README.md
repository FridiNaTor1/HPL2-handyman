# HPL2 Handyman

HPL2 Handyman is a community-maintained fork of the released *Amnesia: The
Dark Descent* game and HPL2 engine source. It modernizes the desktop engine and
brings the game to additional platforms while preserving compatibility with
the original game data. It is not an official Frictional Games release.

This repository and its release packages contain engine code only. **A legal
copy of *Amnesia: The Dark Descent* is required.** At the time of writing, only
the Steam release has been tested; data from other releases may work but is not
yet verified. Frictional Games' copyrighted retail assets are not included.

## Highlights

- Native Vulkan rendering on Windows and Linux, with the original OpenGL path
  retained as a desktop fallback.
- Native SDL2 Wayland support on Linux.
- Linux support for x86-64 and 64-bit ARM.
- Android and PS Vita/PS TV ports with platform-appropriate controls and
  graphics settings. Android requires Android 13 / API 33 or newer and supports
  Vulkan 1.1 or newer on devices with the required dynamic-rendering features;
  Vita uses a purpose-built native
  low-level GXM forward renderer with a hardware-tested 480x272 scene target,
  native-resolution menus and text, lighting-aware decals, gameplay screen
  effects, and memory-conscious loading.
- Better ultrawide behavior, live display-mode changes, high-refresh support,
  and an optional ultrawide projection correction.
- Performance and compatibility work including cached animation poses,
  optional parallel skinning, Android dynamic resolution, and substantial Vita
  1.5 loading, audio-stutter, screen-effect, and frame-time improvements.
- Small, Medium, and Large hint text settings, with the more readable Medium
  size selected by default on Vita.
- A non-blocking Android startup check for newer stable GitHub releases, with
  user-controlled download, installation, and per-version skipping.
- In-game ZIP, TAR, TAR.GZ, and TGZ Custom Story import on Android and Linux.
  Android can also import the required retail game data from an archive.

These changes and the new ports have **not** received complete playthrough
coverage across every platform, Custom Story, hardware combination, and
graphics setting. Vita 1.5 passes automated map-load and save probes for all 33
campaign maps. The demanding Simulacrum 1.1 Custom Story also passes all 18
tested map-entry targets. Emulator coverage is not a substitute for physical
Vita or PS TV testing. Limited physical-Vita testing has reached gameplay
without the earlier startup crash, but frame-rate tuning and full hardware
coverage remain in progress. Expect rough edges and keep backups of important
saves while the ports mature.

## Running a release build

Download the package for your platform from the
[GitHub Releases page](https://github.com/FridiNaTor1/HPL2-handyman/releases).
Release packages do not include the retail game data.

Your retail root is the directory containing both `resources.cfg` and
`config/main_init.cfg`.

| Platform | Where the retail data goes |
| --- | --- |
| Windows | Run the complete package from the Steam retail root with `-cwd`, or copy it beside `resources.cfg`. |
| Linux | Keep the executable and `lib64/` together; run from the Steam retail root with `-cwd`. |
| Android | Install the APK and use **Import Game Data** with a ZIP/TAR archive of the Steam installation. |
| PS Vita / PS TV | Install `Amnesia-Vita-01.50.vpk`, then copy the Steam folder directly into `ux0:data/Amnesia/game/`. First launch recognizes the supported layout; no staging script, mandatory data conversion, or shader module is required. |

On Vita, first launch offers an optional, resumable **Optimize game data** step.
It creates a disposable Vita-sized material-texture cache under
`ux0:data/Amnesia/cache/` while keeping the copied Steam files unchanged;
**Play now** skips it, and it can be started later from Graphics Options. Map
caches are created separately after maps are loaded from source. See the Vita
guide for cache and storage details. Graphics Options also provides a
separately confirmed installation compactor for a narrow allowlist of unneeded
PC files; it never removes textures or Custom Stories.

Desktop example:

```sh
cd "/path/to/SteamLibrary/steamapps/common/Amnesia The Dark Descent"
/path/to/release/Amnesia.bin.x86_64 -cwd
```

The Windows equivalent is to set a shortcut's **Start in** directory to the
retail root and add `-cwd` to its arguments.

See the platform guides for complete install, dependency, build, and runtime
instructions:

- [Windows](docs/WINDOWS.md)
- [Linux, including ARM64](docs/LINUX.md)
- [Android](docs/ANDROID.md)
- [PS Vita and PS TV](docs/VITA.md)

## Custom Stories

On Android and Linux, open **Custom Story** and select **Import Custom Story**.
The importer accepts one story per ZIP, TAR, TAR.GZ, or TGZ archive, validates
its settings and start map, and installs it without overwriting an existing
story. Vita stories are prepared and transferred from a computer instead.

## Reporting issues and contributing

[Issue reports](https://github.com/FridiNaTor1/HPL2-handyman/issues) and pull
requests are welcome. For a useful report, include the platform and
architecture, GPU and driver where applicable, the level or save that
reproduces the problem, and the relevant game log. Please say whether the
problem also occurs in the original Steam build when that comparison is
possible.

## License

The project code is distributed under the GNU General Public License version 3;
see [LICENSE](LICENSE). Bundled third-party components retain their own
licenses and notices. The Android notices are listed in
[amnesia/src/android/THIRD_PARTY_NOTICES.md](amnesia/src/android/THIRD_PARTY_NOTICES.md).
The license does not grant permission to redistribute the retail game assets.
