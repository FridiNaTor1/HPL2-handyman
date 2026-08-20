#!/usr/bin/env bash
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd -- "${script_dir}/../../.." && pwd)
container_dir="${script_dir}/linux-x64"
containerfile="${container_dir}/Containerfile"
image_name=${HPL2_LINUX_X64_IMAGE:-localhost/hpl2-linux-x64:bookworm}
build_dir=${HPL2_LINUX_X64_BUILD_DIR:-${repo_root}/build-linux-x64}
jobs=${HPL2_BUILD_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || printf '4')}
source_date_epoch=${SOURCE_DATE_EPOCH:-$(git -C "${repo_root}" log -1 --format=%ct)}
archive_name=Amnesia-Linux-x86_64.tar.xz

case ${build_dir} in
    "${repo_root}"/*) build_dir_relative=${build_dir#"${repo_root}"/} ;;
    *)
        printf 'HPL2_LINUX_X64_BUILD_DIR must be inside the repository: %s\n' \
            "${build_dir}" >&2
        exit 2
        ;;
esac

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
if [[ ! -f ${repo_root}/HPL2/dependencies/OALWrapper/CMakeLists.txt ]]; then
    printf '%s\n' \
        'HPL2/dependencies.zip has not been extracted into HPL2/dependencies.' >&2
    exit 1
fi

if command -v podman >/dev/null 2>&1; then
    podman_bin=$(command -v podman)
elif [[ -x /run/host/usr/bin/podman ]]; then
    podman_bin=/run/host/usr/bin/podman
else
    printf '%s\n' 'Podman was not found. Install Podman and add it to PATH.' >&2
    exit 1
fi

mkdir -p -- "${build_dir}"

"${podman_bin}" build \
    --platform linux/amd64 \
    --tag "${image_name}" \
    --file "${containerfile}" \
    "${container_dir}"

"${podman_bin}" run --rm \
    --platform linux/amd64 \
    --userns=keep-id \
    --volume "${repo_root}:/work" \
    --workdir /work \
    --env "HPL2_LINUX_X64_BUILD_DIR_RELATIVE=${build_dir_relative}" \
    --env "HPL2_LINUX_X64_JOBS=${jobs}" \
    --env "SOURCE_DATE_EPOCH=${source_date_epoch}" \
    "${image_name}" \
    bash -lc '
        set -euo pipefail
        export LC_ALL=C
        export TZ=UTC
        ulimit -c 0

        if [[ $(uname -m) != x86_64 ]]; then
            printf "Linux x86-64 build container has the wrong architecture: %s\n" \
                "$(uname -m)" >&2
            exit 1
        fi

        build_dir=${HPL2_LINUX_X64_BUILD_DIR_RELATIVE}
        package_dir=${build_dir}/package
        archive_path=${build_dir}/'"${archive_name}"'

        cmake -S amnesia/src -B "${build_dir}" -G Ninja \
            -DCMAKE_BUILD_TYPE=Release \
            -DUSE_SDL2=ON \
            -DHPL2_USE_SYSTEM_SDL2=ON \
            -DHPL2_USE_SYSTEM_LIBRARIES=ON \
            -DHPL2_ENABLE_VULKAN=ON \
            -DHPL2_BUILD_LEGACY_DEPENDENCIES=ON \
            -DHPL2_BUILD_TOOLS=OFF \
            -DHPL2_BUILD_LAUNCHER=OFF \
            -DUSERDIR_RESOURCES=ON

        grep -Fq "CMAKE_BUILD_TYPE:STRING=Release" "${build_dir}/CMakeCache.txt"
        grep -Fq "HPL2_BUILD_LAUNCHER:BOOL=OFF" "${build_dir}/CMakeCache.txt"
        grep -Fq "HPL2_BUILD_TOOLS:BOOL=OFF" "${build_dir}/CMakeCache.txt"
        grep -Fq "HPL2_ENABLE_VULKAN:BOOL=ON" "${build_dir}/CMakeCache.txt"
        grep -Fq "/opt/hpl2-x86_64/lib" "${build_dir}/CMakeCache.txt"

        core_tests=(
            AngelScriptNativeCallTest
            StringUTF8Test
            DeferredRenderScalePolicyTest
            DeferredDynamicResolutionPolicyTest
            PostEffectLogicalExtentPolicyTest
            AndroidLeanInputTest
            MapCacheCompressionTest
            VitaGLSLCompatTest
            MobileLeanInputTest
            VulkanDeviceFeaturePolicyTest
            VulkanTextureCompressionTest
            VulkanShaderTranslatorTest
        )

        cmake --build "${build_dir}" \
            --target GameRelease "${core_tests[@]}" \
            --parallel "${HPL2_LINUX_X64_JOBS}"

        for test_name in "${core_tests[@]}"; do
            test_path=${build_dir}/${test_name}.bin.x86_64
            if [[ ! -x ${test_path} ]]; then
                printf "Expected host test executable was not built: %s\n" \
                    "${test_path}" >&2
                exit 1
            fi
            "${test_path}"
        done

        amnesia/src/BuildScripts/linux-x64/bundle-runtime.sh \
            "${build_dir}/Amnesia.bin.x86_64" \
            "${package_dir}"

        (cd "${package_dir}" &&
            sha256sum --check --strict runtime-manifest.sha256 &&
            sha256sum --check --strict package-manifest.sha256)

        cmake -E rm -f "${archive_path}" "${archive_path}.sha256"
        tar --create --format=gnu --sort=name \
            --mtime="@${SOURCE_DATE_EPOCH}" \
            --owner=0 --group=0 --numeric-owner \
            --mode="u+rwX,go+rX,go-w" \
            --exclude="package/.hpl2-linux-x64-package" \
            --transform="s,^package,'"${archive_name%.tar.xz}"'," \
            --directory "${build_dir}" package \
            | xz --threads=1 --check=crc64 -9e > "${archive_path}"
        (cd "${build_dir}" &&
            sha256sum -- "'"${archive_name}"'" \
                > "'"${archive_name}"'.sha256")

        printf "Linux x86-64 runtime ABI requirements:\n"
        tail -n 1 "${package_dir}/runtime-abi.txt"
        printf "Linux x86-64 archive checksum:\n"
        cat "${archive_path}.sha256"
    '

printf 'Linux x86-64 package: %s\n' "${build_dir}/package"
printf 'Linux x86-64 release archive: %s\n' \
    "${build_dir}/${archive_name}"
