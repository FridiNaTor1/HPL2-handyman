#!/usr/bin/env bash
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd -- "${script_dir}/../../.." && pwd)
containerfile="${script_dir}/linux-arm64/Containerfile"
toolchain_file="amnesia/src/BuildScripts/linux-arm64/toolchain-aarch64.cmake"
image_name=${HPL2_LINUX_ARM64_IMAGE:-localhost/hpl2-linux-arm64:bookworm}
build_dir=${HPL2_LINUX_ARM64_BUILD_DIR:-${repo_root}/build-linux-arm64}
jobs=${HPL2_BUILD_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || printf '4')}

case ${build_dir} in
    "${repo_root}"/*) build_dir_relative=${build_dir#"${repo_root}"/} ;;
    *)
        printf 'HPL2_LINUX_ARM64_BUILD_DIR must be inside the repository: %s\n' \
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
    "${script_dir}/linux-arm64"

podman run --rm \
    --userns=keep-id \
    --volume "${repo_root}:/work" \
    --workdir /work \
    --env "HPL2_LINUX_ARM64_BUILD_DIR_RELATIVE=${build_dir_relative}" \
    --env "HPL2_LINUX_ARM64_JOBS=${jobs}" \
    "${image_name}" \
    bash -lc '
        set -euo pipefail
        ulimit -c 0
        cmake -S amnesia/src -B "${HPL2_LINUX_ARM64_BUILD_DIR_RELATIVE}" -G Ninja \
            -DCMAKE_TOOLCHAIN_FILE="/work/'"${toolchain_file}"'" \
            -DCMAKE_BUILD_TYPE=Release \
            -DUSE_SDL2=ON \
            -DHPL2_USE_SYSTEM_SDL2=ON \
            -DHPL2_USE_SYSTEM_LIBRARIES=ON \
            -DHPL2_ENABLE_VULKAN=ON \
            -DHPL2_SHADERC_INCLUDE_DIR=/opt/hpl2-aarch64/include \
            -DHPL2_SHADERC_LIBRARY=/opt/hpl2-aarch64/lib/libshaderc_combined.a \
            -DHPL2_BUILD_LEGACY_DEPENDENCIES=ON \
            -DHPL2_BUILD_TOOLS=OFF \
            -DHPL2_BUILD_LAUNCHER=OFF \
            -DUSERDIR_RESOURCES=ON
        cmake --build "${HPL2_LINUX_ARM64_BUILD_DIR_RELATIVE}" \
            --target Amnesia VulkanShaderTranslatorTest AngelScriptNativeCallTest \
            --parallel "${HPL2_LINUX_ARM64_JOBS}"
        qemu-aarch64-static -L /usr/aarch64-linux-gnu \
            "${HPL2_LINUX_ARM64_BUILD_DIR_RELATIVE}/VulkanShaderTranslatorTest.bin.aarch64"
        qemu-aarch64-static -L /usr/aarch64-linux-gnu \
            "${HPL2_LINUX_ARM64_BUILD_DIR_RELATIVE}/AngelScriptNativeCallTest.bin.aarch64"
        amnesia/src/BuildScripts/linux-arm64/bundle-runtime.sh \
            "${HPL2_LINUX_ARM64_BUILD_DIR_RELATIVE}/Amnesia.bin.aarch64" \
            "${HPL2_LINUX_ARM64_BUILD_DIR_RELATIVE}/package"
        (cd "${HPL2_LINUX_ARM64_BUILD_DIR_RELATIVE}/package" &&
            sha256sum --check runtime-manifest.sha256)
        package_root=$(realpath \
            "${HPL2_LINUX_ARM64_BUILD_DIR_RELATIVE}/package")
        loader_output=$(qemu-aarch64-static -L /usr/aarch64-linux-gnu \
            /usr/aarch64-linux-gnu/lib/ld-linux-aarch64.so.1 \
            --list \
            "${package_root}/Amnesia.bin.aarch64")
        printf "%s\n" "${loader_output}"
        printf "%s\n" \
            "ARM64 loader resolution passed without a library-path override."
    '

printf 'Linux ARM64 package: %s\n' "${build_dir}/package"
