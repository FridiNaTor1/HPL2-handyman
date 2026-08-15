#!/bin/sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
source_root=$(CDPATH= cd -- "${script_dir}/../../.." && pwd)
android_root="${source_root}/amnesia/src/android"
sdl_dir="${android_root}/.deps/SDL2-2.32.10"
dependency_archive="${source_root}/HPL2/dependencies.zip"
oalwrapper_marker="${source_root}/HPL2/dependencies/OALWrapper/CMakeLists.txt"
sdl_archive_url="https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz"
sdl_archive_sha256="5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165"
android_abis=${HPL2_ANDROID_ABIS:-arm64-v8a}
android_variant=${HPL2_ANDROID_VARIANT:-relwithdebinfo}
container_image=${HPL2_ANDROID_CONTAINER_IMAGE:-hpl2-android-r29}

case "${android_abis}" in
    arm64-v8a|x86_64) ;;
    *)
        printf 'HPL2_ANDROID_ABIS must be exactly arm64-v8a or x86_64.\n' >&2
        exit 2
        ;;
esac

if [ ! -f "${oalwrapper_marker}" ]; then
    if [ ! -f "${dependency_archive}" ]; then
        printf 'Bundled dependency archive not found: %s\n' \
            "${dependency_archive}" >&2
        exit 1
    fi
    unzip -qo "${dependency_archive}" 'dependencies/*' \
        -d "${source_root}/HPL2"
fi
if [ ! -f "${oalwrapper_marker}" ]; then
    printf 'OALWrapper extraction failed: %s\n' "${oalwrapper_marker}" >&2
    exit 1
fi

case "${android_variant}" in
    debug)
        gradle_task=assembleDebug
        apk_variant=debug
        apk_file=app-debug.apk
        output_variant=debug
        ;;
    relwithdebinfo|relWithDebInfo)
        gradle_task=assembleRelWithDebInfo
        apk_variant=relWithDebInfo
        apk_file=app-relWithDebInfo.apk
        # This package remains debuggable and debug-signed for deploy/run-as;
        # only its native CMake configuration is production-optimized.
        output_variant=debug
        ;;
    release)
        gradle_task=assembleRelease
        apk_variant=release
        apk_file=app-release-unsigned.apk
        output_variant=release-unsigned
        ;;
    *)
        printf 'HPL2_ANDROID_VARIANT must be relwithdebinfo, debug, or release.\n' >&2
        exit 2
        ;;
esac
apk_source="${android_root}/app/build/outputs/apk/${apk_variant}/${apk_file}"

if [ ! -f "${sdl_dir}/CMakeLists.txt" ]; then
    prep_dir=$(mktemp -d)
    trap 'find "${prep_dir}" -mindepth 1 -delete; rmdir "${prep_dir}"' EXIT HUP INT TERM
    curl -fL --retry 3 -o "${prep_dir}/SDL2.tar.gz" "${sdl_archive_url}"
    printf '%s  %s\n' "${sdl_archive_sha256}" "${prep_dir}/SDL2.tar.gz" | sha256sum -c -
    tar -xzf "${prep_dir}/SDL2.tar.gz" -C "${prep_dir}"
    mkdir -p "${android_root}/.deps"
    mv "${prep_dir}/SDL2-2.32.10" "${sdl_dir}"
fi

if [ -n "${HPL2_CONTAINER_ENGINE:-}" ]; then
    container_engine=${HPL2_CONTAINER_ENGINE}
elif command -v podman >/dev/null 2>&1; then
    container_engine=podman
elif command -v docker >/dev/null 2>&1; then
    container_engine=docker
else
    printf 'A working podman or docker command is required.\n' >&2
    exit 1
fi

"${container_engine}" build \
    --tag "${container_image}" \
    --file "${script_dir}/android/Containerfile" \
    "${script_dir}/android"

run_user_args=
if [ "${container_engine}" = podman ]; then
    run_user_args="--userns=keep-id --user $(id -u):$(id -g)"
fi

# Word splitting is intentional for the container runtime's option vector.
# shellcheck disable=SC2086
# Gradle's incremental APK packager can retain unreachable bytes from the
# previous ABI when the same variant output is rewritten. Removing only the
# final package preserves all native/object caches while forcing a compact APK.
rm -f -- "${apk_source}"
"${container_engine}" run --rm ${run_user_args} \
    --volume "${source_root}:/workspace" \
    --workdir /workspace/amnesia/src/android \
    --env GRADLE_USER_HOME=/workspace/build/android-gradle \
    --env ANDROID_USER_HOME=/workspace/build/android-home \
    "${container_image}" \
    gradle --no-daemon ":app:${gradle_task}" \
        "-PHPL2_ANDROID_ABIS=${android_abis}" \
        -PHPL2_SDL2_SOURCE=/workspace/amnesia/src/android/.deps/SDL2-2.32.10

abi_label=$(printf '%s' "${android_abis}" | tr ',' '_')
apk_output="${source_root}/build/android/Amnesia-${output_variant}-${abi_label}.apk"
mkdir -p "$(dirname -- "${apk_output}")"
install -m 0644 "${apk_source}" "${apk_output}"
printf 'APK: %s\n' "${apk_output}"
if [ "${android_variant}" = release ]; then
    printf 'Release APK is unsigned; sign it before installation or distribution.\n'
fi
