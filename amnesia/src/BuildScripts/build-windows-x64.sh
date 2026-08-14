#!/usr/bin/env bash
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd -- "${script_dir}/../../.." && pwd)
containerfile="${script_dir}/windows-x64/Containerfile"
image_name=${HPL2_WINDOWS_IMAGE:-localhost/hpl2-windows-x64:fedora42}
build_dir=${HPL2_WINDOWS_BUILD_DIR:-${repo_root}/build-windows-x64}
jobs=${HPL2_BUILD_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || printf '4')}

case ${build_dir} in
    "${repo_root}"/*) build_dir_relative=${build_dir#"${repo_root}"/} ;;
    *)
        printf 'HPL2_WINDOWS_BUILD_DIR must be inside the repository: %s\n' \
            "${build_dir}" >&2
        exit 2
        ;;
esac

if ! command -v podman >/dev/null 2>&1; then
    printf '%s\n' 'Podman was not found. Install Podman and add it to PATH.' >&2
    exit 1
fi

mkdir -p -- "${build_dir}"

podman build \
    --tag "${image_name}" \
    --file "${containerfile}" \
    "${repo_root}"

podman run --rm \
    --userns=keep-id \
    --volume "${repo_root}:/work" \
    --workdir /work \
    --env "HPL2_WINDOWS_BUILD_DIR_RELATIVE=${build_dir_relative}" \
    --env "HPL2_WINDOWS_BUILD_JOBS=${jobs}" \
    "${image_name}" \
    bash -lc '
        set -euo pipefail
        cmake -S amnesia/src -B "${HPL2_WINDOWS_BUILD_DIR_RELATIVE}" -G Ninja \
            -DCMAKE_TOOLCHAIN_FILE=/usr/share/mingw/toolchain-mingw64.cmake \
            -DCMAKE_BUILD_TYPE=Release \
            -DUSE_SDL2=ON \
            -DHPL2_USE_SYSTEM_SDL2=ON \
            -DHPL2_ENABLE_VULKAN=ON \
            -DHPL2_BUILD_LEGACY_DEPENDENCIES=ON \
            -DHPL2_BUILD_TOOLS=OFF \
            -DHPL2_BUILD_LAUNCHER=OFF \
            -DUSERDIR_RESOURCES=ON
        cmake --build "${HPL2_WINDOWS_BUILD_DIR_RELATIVE}" \
            --target GameRelease --parallel "${HPL2_WINDOWS_BUILD_JOBS}"
        amnesia/src/BuildScripts/windows-x64/bundle-runtime.sh \
            "${HPL2_WINDOWS_BUILD_DIR_RELATIVE}/Amnesia.exe" \
            "${HPL2_WINDOWS_BUILD_DIR_RELATIVE}/package"
    '

printf 'Windows x64 package: %s\n' "${build_dir}/package"
