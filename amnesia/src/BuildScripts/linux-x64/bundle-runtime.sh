#!/usr/bin/env bash
set -euo pipefail

export LC_ALL=C

if (( $# != 2 )); then
    printf 'usage: %s /path/to/Amnesia.bin.x86_64 /path/to/package\n' \
        "$0" >&2
    exit 2
fi

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd -- "${script_dir}/../../../.." && pwd)
executable=$(realpath -- "$1")
package_dir=$(realpath -m -- "$2")
readelf=${X86_64_READELF:-readelf}
objcopy=${X86_64_OBJCOPY:-objcopy}
ldconfig=${X86_64_LDCONFIG:-}

if [[ -z ${ldconfig} ]]; then
    if command -v ldconfig >/dev/null 2>&1; then
        ldconfig=$(command -v ldconfig)
    elif [[ -x /usr/sbin/ldconfig ]]; then
        ldconfig=/usr/sbin/ldconfig
    else
        printf '%s\n' 'Required packaging command was not found: ldconfig' >&2
        exit 1
    fi
fi

for command_name in file patchelf "${readelf}" "${objcopy}"; do
    if ! command -v "${command_name}" >/dev/null 2>&1; then
        printf 'Required packaging command was not found: %s\n' \
            "${command_name}" >&2
        exit 1
    fi
done

if [[ ! -f ${executable} ]]; then
    printf 'Linux x86-64 executable not found: %s\n' "${executable}" >&2
    exit 1
fi

verify_x86_64_elf()
{
    local path=$1
    if ! "${readelf}" -h "${path}" 2>/dev/null | \
            grep -Fq 'Class:                             ELF64' ||
       ! "${readelf}" -h "${path}" 2>/dev/null | \
            grep -Fq 'Machine:                           Advanced Micro Devices X86-64'; then
        printf 'Refusing to package a non-x86-64 ELF file: %s\n' "${path}" >&2
        file "${path}" >&2
        exit 1
    fi
}

verify_x86_64_elf "${executable}"

case ${package_dir} in
    /|"${repo_root}")
        printf 'Refusing unsafe package output directory: %s\n' \
            "${package_dir}" >&2
        exit 2
        ;;
esac

package_sentinel="${package_dir}/.hpl2-linux-x64-package"
if [[ -e ${package_dir} && ! -d ${package_dir} ]]; then
    printf 'Package output is not a directory: %s\n' "${package_dir}" >&2
    exit 1
fi
if [[ -d ${package_dir} && ! -e ${package_sentinel} ]] &&
   [[ -n $(find "${package_dir}" -mindepth 1 -maxdepth 1 -print -quit) ]]; then
    printf 'Refusing to overwrite an unmanaged non-empty directory: %s\n' \
        "${package_dir}" >&2
    exit 1
fi

cmake -E make_directory "${package_dir}/lib64"
: > "${package_sentinel}"
find "${package_dir}" -maxdepth 1 -type f \
    \( -name 'Amnesia.bin.x86_64' -o -name 'LICENSE' -o \
       -name 'README.txt' -o -name 'runtime-*.txt' -o \
       -name 'runtime-*.sha256' -o -name 'package-manifest.sha256' \) \
    -delete
find "${package_dir}/lib64" -mindepth 1 -maxdepth 1 -delete

cmake -E copy "${executable}" "${package_dir}/Amnesia.bin.x86_64"
cmake -E copy "${repo_root}/LICENSE" "${package_dir}/LICENSE"
cmake -E copy "${script_dir}/README.txt" "${package_dir}/README.txt"
"${objcopy}" --strip-unneeded "${package_dir}/Amnesia.bin.x86_64"
patchelf --set-rpath '$ORIGIN/lib64' \
    "${package_dir}/Amnesia.bin.x86_64"
if ! "${readelf}" -d "${package_dir}/Amnesia.bin.x86_64" |
        grep -Fq 'Library runpath: [$ORIGIN/lib64]'; then
    printf '%s\n' 'Could not set the executable origin-relative RUNPATH.' >&2
    exit 1
fi

declare -A visited=()
declare -a queue=("${package_dir}/Amnesia.bin.x86_64")
declare -a bundled=()
declare -a imports=()

is_target_system_library()
{
    local name=$1
    [[ ${name} == ld-linux-x86-64.so.* ]] ||
    [[ ${name} =~ ^lib(c|m|mvec|dl|pthread|rt|resolv|util|anl|nss_[^.]+)\.so ]] ||
    [[ ${name} == libgcc_s.so.* ]] ||
    [[ ${name} == libexpat.so.* ]] ||
    [[ ${name} =~ ^lib(GL|OpenGL|GLX|GLdispatch|EGL|GLES|vulkan|drm|gbm)\.so ]] ||
    [[ ${name} =~ ^lib(X11(-xcb)?|Xau|Xdmcp|Xext|Xfixes|Xi|Xrandr|Xrender|Xss|Xcursor|xcb[^.]*)\.so ]] ||
    [[ ${name} =~ ^lib(wayland|xkbcommon|udev|dbus)[^/]*\.so ]]
}

find_runtime_library()
{
    local name=$1
    local candidate
    candidate=$("${ldconfig}" -p | awk -v library_name="${name}" \
        '$1 == library_name && /x86-64/ { print $NF; exit }')
    if [[ -z ${candidate} ]]; then
        candidate=$(find /usr/lib/x86_64-linux-gnu /lib/x86_64-linux-gnu \
            -maxdepth 2 \( -type f -o -type l \) -name "${name}" \
            -print -quit 2>/dev/null || true)
    fi
    [[ -n ${candidate} ]] || return 1
    readlink -f -- "${candidate}"
}

while (( ${#queue[@]} > 0 )); do
    current=${queue[0]}
    queue=("${queue[@]:1}")
    consumer=${current#"${package_dir}/"}

    while IFS= read -r library_name; do
        [[ -n ${library_name} ]] || continue

        if is_target_system_library "${library_name}"; then
            imports+=("${consumer}|${library_name}|system")
            continue
        fi

        imports+=("${consumer}|${library_name}|lib64/${library_name}")
        [[ -z ${visited[${library_name}]+x} ]] || continue
        visited[${library_name}]=1

        if ! library_path=$(find_runtime_library "${library_name}"); then
            printf 'Required x86-64 runtime library was not found: %s\n' \
                "${library_name}" >&2
            exit 1
        fi
        verify_x86_64_elf "${library_path}"

        destination="${package_dir}/lib64/${library_name}"
        cmake -E copy "${library_path}" "${destination}"
        "${objcopy}" --strip-unneeded "${destination}"
        # DT_RUNPATH is not inherited by transitive dependencies. Every
        # bundled library therefore receives its own origin-relative path.
        patchelf --set-rpath '$ORIGIN' "${destination}"
        if ! "${readelf}" -d "${destination}" |
                grep -Fq 'Library runpath: [$ORIGIN]'; then
            printf 'Could not set origin-relative RUNPATH: %s\n' \
                "${destination}" >&2
            exit 1
        fi

        bundled+=("lib64/${library_name}")
        queue+=("${destination}")
    done < <("${readelf}" -d "${current}" 2>/dev/null |
        sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')
done

{
    printf 'Amnesia.bin.x86_64\n'
    printf '%s\n' "${bundled[@]}" | sort -u
} > "${package_dir}/runtime-manifest.txt"

printf '%s\n' "${imports[@]}" | sort -u \
    > "${package_dir}/runtime-imports.txt"

while IFS= read -r relative_path; do
    verify_x86_64_elf "${package_dir}/${relative_path}"
    printf '%s|%s\n' "${relative_path}" \
        "$(file -b -- "${package_dir}/${relative_path}")"
done < "${package_dir}/runtime-manifest.txt" \
    > "${package_dir}/runtime-elf.txt"

required_version()
{
    local path=$1
    local namespace=$2
    local result
    result=$("${readelf}" --dyn-syms --wide "${path}" 2>/dev/null |
        awk '$7 == "UND" { print $8 }' |
        sed -n "s/.*@\\(${namespace}_[0-9.]*\\).*/\\1/p" |
        sort -Vu | tail -n 1)
    printf '%s' "${result:--}"
}

all_glibc=$(mktemp)
all_glibcxx=$(mktemp)
all_cxxabi=$(mktemp)
trap 'rm -f -- "${all_glibc}" "${all_glibcxx}" "${all_cxxabi}"' EXIT

printf 'file|max-glibc|max-glibcxx|max-cxxabi\n' \
    > "${package_dir}/runtime-abi.txt"
while IFS= read -r relative_path; do
    path="${package_dir}/${relative_path}"
    glibc=$(required_version "${path}" GLIBC)
    glibcxx=$(required_version "${path}" GLIBCXX)
    cxxabi=$(required_version "${path}" CXXABI)
    printf '%s|%s|%s|%s\n' \
        "${relative_path}" "${glibc}" "${glibcxx}" "${cxxabi}" \
        >> "${package_dir}/runtime-abi.txt"
    [[ ${glibc} == - ]] || printf '%s\n' "${glibc}" >> "${all_glibc}"
    [[ ${glibcxx} == - ]] || printf '%s\n' "${glibcxx}" >> "${all_glibcxx}"
    [[ ${cxxabi} == - ]] || printf '%s\n' "${cxxabi}" >> "${all_cxxabi}"
done < "${package_dir}/runtime-manifest.txt"

max_glibc=$(sort -Vu "${all_glibc}" | tail -n 1)
max_glibcxx=$(sort -Vu "${all_glibcxx}" | tail -n 1)
max_cxxabi=$(sort -Vu "${all_cxxabi}" | tail -n 1)
printf 'package-maximum|%s|%s|%s\n' \
    "${max_glibc:--}" "${max_glibcxx:--}" "${max_cxxabi:--}" \
    >> "${package_dir}/runtime-abi.txt"

loader=$("${readelf}" -l "${package_dir}/Amnesia.bin.x86_64" |
    sed -n 's/.*Requesting program interpreter: \([^]]*\)\].*/\1/p')
if [[ -z ${loader} || ! -x ${loader} ]]; then
    printf 'The x86-64 ELF loader was not found: %s\n' "${loader}" >&2
    exit 1
fi
loader_output=$(env -u LD_LIBRARY_PATH "${loader}" --list \
    "${package_dir}/Amnesia.bin.x86_64")
if grep -Fq 'not found' <<< "${loader_output}"; then
    printf '%s\n' "${loader_output}" >&2
    printf '%s\n' 'The packaged runtime has an unresolved shared library.' >&2
    exit 1
fi

while IFS='|' read -r _consumer library_name resolution; do
    if [[ ${resolution} == lib64/* ]] &&
       ! grep -Fq \
           "${library_name} => ${package_dir}/lib64/${library_name}" \
           <<< "${loader_output}"; then
        printf 'Bundled library did not resolve through lib64: %s\n' \
            "${library_name}" >&2
        printf '%s\n' "${loader_output}" >&2
        exit 1
    fi
done < "${package_dir}/runtime-imports.txt"

while IFS= read -r loader_line; do
    normalized_line=${loader_line//${package_dir}/\$PACKAGE}
    if [[ ${normalized_line} =~ ^(.*)[[:space:]]+\(0x[0-9a-fA-F]+\)$ ]]; then
        normalized_line=${BASH_REMATCH[1]}
    fi
    printf '%s\n' "${normalized_line}"
done <<< "${loader_output}" > "${package_dir}/runtime-loader.txt"

while IFS= read -r relative_path; do
    (cd "${package_dir}" && sha256sum -- "${relative_path}")
done < "${package_dir}/runtime-manifest.txt" \
    > "${package_dir}/runtime-manifest.sha256"

find "${package_dir}" -mindepth 1 -type f \
    ! -name '.hpl2-linux-x64-package' \
    ! -name 'package-manifest.sha256' \
    -printf '%P\n' | sort |
while IFS= read -r relative_path; do
    (cd "${package_dir}" && sha256sum -- "${relative_path}")
done > "${package_dir}/package-manifest.sha256"

file "${package_dir}/Amnesia.bin.x86_64"
printf 'Bundled %d x86-64 runtime libraries in %s\n' \
    "${#bundled[@]}" "${package_dir}"
printf 'Maximum package ABI requirements: GLIBC=%s GLIBCXX=%s CXXABI=%s\n' \
    "${max_glibc:--}" "${max_glibcxx:--}" "${max_cxxabi:--}"
