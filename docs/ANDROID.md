# Android

The Android port targets Android 13 / API 33 or newer and requires a Vulkan
1.3-capable device. Release phone builds target ARM64 (`arm64-v8a`); an x86-64
variant is available for emulator testing. Touch, motion, and standard game
controllers are supported.

This is a new port. Device and driver behavior varies, and the full campaign
has not yet been thoroughly tested.

## Install a release APK and game data

Install the Android APK from the project's GitHub release. Android may ask you
to allow installation from the app that opened the APK. A self-built Release
APK is unsigned and must be signed before Android will install it.

The APK contains no retail assets. You need a legal *Amnesia: The Dark
Descent* installation; only Steam data has been tested.

1. On a computer, create a ZIP, TAR, TAR.GZ, or TGZ archive of the installed
   Steam game directory. A normal `steamapps/common/...` wrapper is accepted.
2. Copy the archive to the Android device.
3. Start Amnesia and choose **Import Game Data**.
4. Select the archive with Android's document picker and wait for validation
   and extraction to finish.

The retail root inside the archive must contain `resources.cfg` and
`config/main_init.cfg`. Data is installed into app-private storage; no manual
Android directory layout or broad storage permission is required. The source
archive is not changed. Allow enough temporary free space for both the archive
and its extracted contents.

To add a Custom Story, open **Custom Story**, choose **Import Custom Story**,
and select a ZIP, TAR, TAR.GZ, or TGZ containing exactly one story. The game
validates the story and installs it without overwriting an existing one.

## Build an ARM64 Release APK

### Host dependencies

- A POSIX shell, `curl`, `tar`, `unzip`, and SHA-256 utilities.
- Podman or Docker available on `PATH`.
- Network access for the first build.
- The repository's `HPL2/dependencies.zip` archive. The build wrapper extracts
  the required OALWrapper source automatically when necessary.
- Android SDK Build Tools' `apksigner` and a release key when preparing an APK
  for installation or distribution.

The container supplies Java 17, Gradle 8.9, Android SDK 35, Build Tools 35.0.0,
NDK r29, CMake 3.22.1, and the remaining pinned source dependencies.

From the repository root:

```sh
HPL2_ANDROID_VARIANT=release \
  ./amnesia/src/BuildScripts/build-android.sh
```

The unsigned ARM64 result is:

```text
build/android/Amnesia-release-unsigned-arm64-v8a.apk
```

Use a stable private release key and Android SDK's `apksigner` before
distribution. Keep that key safe: future APK updates using the same application
ID must be signed by the same key.

```sh
apksigner sign --ks /path/to/release-key.jks \
  --out Amnesia-release-arm64-v8a.apk \
  build/android/Amnesia-release-unsigned-arm64-v8a.apk
apksigner verify --verbose Amnesia-release-arm64-v8a.apk
```

To build the emulator ABI instead:

```sh
HPL2_ANDROID_VARIANT=release HPL2_ANDROID_ABIS=x86_64 \
  ./amnesia/src/BuildScripts/build-android.sh
```

Only one ABI may be selected per invocation. The Android build is Vulkan-only.

For development-only deployment over ADB, see
`amnesia/src/BuildScripts/deploy-android.sh`. It expects a debuggable APK, not
the unsigned Release package.

Third-party Java dependencies and their notices are documented in
[amnesia/src/android/THIRD_PARTY_NOTICES.md](../amnesia/src/android/THIRD_PARTY_NOTICES.md).
