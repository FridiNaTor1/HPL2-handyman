#!/usr/bin/env bash
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd -- "${script_dir}/../../.." && pwd)
containerfile="${script_dir}/linux-arm64/Containerfile"
toolchain_file="amnesia/src/BuildScripts/linux-arm64/toolchain-aarch64.cmake"
image_name=${HPL2_LINUX_ARM64_IMAGE:-localhost/hpl2-linux-arm64:bookworm}
build_dir=${HPL2_LINUX_ARM64_BUILD_DIR:-${repo_root}/build-linux-arm64}
jobs=${HPL2_BUILD_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || printf '4')}
source_date_epoch=${SOURCE_DATE_EPOCH:-$(git -C "${repo_root}" log -1 --format=%ct)}
archive_name=Amnesia-Linux-aarch64.tar.xz

case ${build_dir} in
    "${repo_root}"/*) build_dir_relative=${build_dir#"${repo_root}"/} ;;
    *)
        printf 'HPL2_LINUX_ARM64_BUILD_DIR must be inside the repository: %s\n' \
            "${build_dir}" >&2
        exit 2
        ;;
esac

if command -v podman >/dev/null 2>&1; then
    podman_bin=$(command -v podman)
elif [[ -x /run/host/usr/bin/podman ]]; then
    podman_bin=/run/host/usr/bin/podman
else
    printf '%s\n' 'Podman was not found. Install Podman and add it to PATH.' >&2
    exit 1
fi
if [[ ${build_dir_relative} == . || -z ${build_dir_relative} ]]; then
    printf '%s\n' 'Refusing to use the repository root as the build directory.' >&2
    exit 2
fi
if [[ ! ${jobs} =~ ^[1-9][0-9]*$ ]]; then
    printf 'HPL2_BUILD_JOBS must be a positive integer: %s\n' "${jobs}" >&2
    exit 2
fi
if [[ ! ${source_date_epoch} =~ ^[0-9]+$ ]]; then
    printf 'SOURCE_DATE_EPOCH must be a non-negative integer: %s\n' \
        "${source_date_epoch}" >&2
    exit 2
fi

mkdir -p -- "${build_dir}"

"${podman_bin}" build \
    --tag "${image_name}" \
    --file "${containerfile}" \
    "${script_dir}/linux-arm64"

"${podman_bin}" run --rm \
    --userns=keep-id \
    --volume "${repo_root}:/work" \
    --workdir /work \
    --env "HPL2_LINUX_ARM64_BUILD_DIR_RELATIVE=${build_dir_relative}" \
    --env "HPL2_LINUX_ARM64_JOBS=${jobs}" \
    --env "SOURCE_DATE_EPOCH=${source_date_epoch}" \
    "${image_name}" \
    bash -lc '
        set -euo pipefail
        export LC_ALL=C
        export TZ=UTC
        ulimit -c 0
        build_dir=${HPL2_LINUX_ARM64_BUILD_DIR_RELATIVE}
        package_dir=${build_dir}/package
        archive_path=${build_dir}/'"${archive_name}"'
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
            "${package_dir}"
        (cd "${HPL2_LINUX_ARM64_BUILD_DIR_RELATIVE}/package" &&
            sha256sum --check --strict runtime-manifest.sha256 &&
            sha256sum --check --strict package-manifest.sha256)

        cmake -E rm -f "${archive_path}" "${archive_path}.sha256"
        tar --create --format=gnu --sort=name \
            --mtime="@${SOURCE_DATE_EPOCH}" \
            --owner=0 --group=0 --numeric-owner \
            --mode="u+rwX,go+rX,go-w" \
            --exclude="package/.hpl2-linux-arm64-package" \
            --transform="s,^package,'"${archive_name%.tar.xz}"'," \
            --directory "${build_dir}" package \
            | xz --threads=1 --check=crc64 -9e > "${archive_path}"
        (cd "${build_dir}" &&
            sha256sum -- '"${archive_name}"' \
                > '"${archive_name}"'.sha256)

        printf "Linux ARM64 runtime ABI requirements:\n"
        tail -n 1 "${package_dir}/runtime-abi.txt"
        printf "Linux ARM64 archive checksum:\n"
        cat "${archive_path}.sha256"
    '

printf 'Linux ARM64 package: %s\n' "${build_dir}/package"
printf 'Linux ARM64 release archive: %s\n' \
    "${build_dir}/${archive_name}"
