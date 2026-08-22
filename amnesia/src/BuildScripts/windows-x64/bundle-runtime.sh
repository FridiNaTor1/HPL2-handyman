#!/usr/bin/env bash
set -euo pipefail

if (( $# != 2 )); then
    printf 'usage: %s /path/to/Amnesia.exe /path/to/package\n' "$0" >&2
    exit 2
fi

executable=$1
package_dir=$2
mingw_root=${MINGW_ROOT:-/usr/x86_64-w64-mingw32/sys-root/mingw}
objdump=${MINGW_OBJDUMP:-x86_64-w64-mingw32-objdump}
strip=${MINGW_STRIP:-x86_64-w64-mingw32-strip}

if [[ ! -f ${executable} ]]; then
    printf 'Windows executable not found: %s\n' "${executable}" >&2
    exit 1
fi
if ! file "${executable}" | grep -q 'PE32+.*x86-64'; then
    printf 'Refusing to package a non-x64 Windows executable: %s\n' "${executable}" >&2
    file "${executable}" >&2
    exit 1
fi

cmake -E make_directory "${package_dir}"
find "${package_dir}" -maxdepth 1 -type f \
    \( -iname '*.dll' -o -iname '*.exe' -o -name 'runtime-manifest.txt' \) \
    -delete
cmake -E copy_if_different "${executable}" "${package_dir}/Amnesia.exe"

declare -A visited=()
declare -a queue=("${package_dir}/Amnesia.exe")
declare -a bundled=()
declare -a package_pe_files=("${package_dir}/Amnesia.exe")

is_windows_system_dll()
{
    local name=${1,,}
    [[ ${name} =~ ^(advapi32|avrt|bcrypt|cfgmgr32|comctl32|comdlg32|crypt32|d3d11|dcomp|dinput8|dwmapi|dxgi|gdi32|glu32|hid|imm32|iphlpapi|kernel32|mpr|msimg32|msvcrt|ntdll|ole32|oleaut32|opengl32|powrprof|propsys|psapi|rpcrt4|secur32|setupapi|shell32|shlwapi|ucrtbase|user32|userenv|uuid|version|winhttp|wininet|winmm|winspool|wintrust|ws2_32|wtsapi32)\.dll$ ]] ||
    [[ ${name} == api-ms-win-*.dll ]] ||
    [[ ${name} == ext-ms-win-*.dll ]]
}

find_runtime_dll()
{
    local name=$1
    local candidate
    candidate=$(find \
        "${mingw_root}/bin" \
        /usr/lib/gcc/x86_64-w64-mingw32 \
        -type f -iname "${name}" -print -quit 2>/dev/null || true)
    [[ -n ${candidate} ]] || return 1
    printf '%s\n' "${candidate}"
}

while (( ${#queue[@]} > 0 )); do
    current=${queue[0]}
    queue=("${queue[@]:1}")

    while IFS= read -r dll_name; do
        [[ -n ${dll_name} ]] || continue
        key=${dll_name,,}
        [[ -z ${visited[${key}]+x} ]] || continue
        visited[${key}]=1

        if is_windows_system_dll "${dll_name}"; then
            continue
        fi

        if ! dll_path=$(find_runtime_dll "${dll_name}"); then
            printf 'Required non-system DLL was not found in the MinGW sysroot: %s\n' \
                "${dll_name}" >&2
            exit 1
        fi

        destination="${package_dir}/$(basename -- "${dll_path}")"
        cmake -E copy_if_different "${dll_path}" "${destination}"
        bundled+=("$(basename -- "${destination}")")
        package_pe_files+=("${destination}")
        queue+=("${destination}")
    done < <("${objdump}" -p "${current}" | sed -n 's/^[[:space:]]*DLL Name: //p')
done

if ! command -v "${strip}" >/dev/null 2>&1; then
    printf 'MinGW strip tool was not found: %s\n' "${strip}" >&2
    exit 1
fi

# Validate the complete closure before changing any package binary. The build
# tree and MinGW sysroot retain their symbols; only release-package copies are
# stripped.
for pe_file in "${package_pe_files[@]}"; do
    if ! file "${pe_file}" | grep -q 'PE32+.*x86-64'; then
        printf 'Refusing to package a non-x64 Windows runtime: %s\n' \
            "${pe_file}" >&2
        file "${pe_file}" >&2
        exit 1
    fi
done
for pe_file in "${package_pe_files[@]}"; do
    "${strip}" --strip-unneeded "${pe_file}"
done

{
    printf 'Amnesia.exe\n'
    printf '%s\n' "${bundled[@]}" | sort -fu
} > "${package_dir}/runtime-manifest.txt"

file "${package_dir}/Amnesia.exe"
printf 'Bundled %d MinGW runtime DLLs in %s\n' "${#bundled[@]}" "${package_dir}"
