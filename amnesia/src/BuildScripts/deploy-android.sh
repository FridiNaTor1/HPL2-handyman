#!/bin/sh
set -eu

if [ "$#" -lt 1 ] || [ "$#" -gt 2 ]; then
    printf 'Usage: %s RETAIL_GAME_DIRECTORY [APK]\n' "$0" >&2
    exit 2
fi

retail_dir=$1
apk_path=${2:-}
package_name=com.frictionalgames.amnesia
activity_name=.LauncherActivity
private_data_dir="files/game"
private_staging_dir="files/game.deploying"
private_backup_dir="files/game.previous"
external_data_dir="/sdcard/Android/data/${package_name}/files/game"
external_staging_dir="/sdcard/Android/data/${package_name}/files/game.deploying"
external_backup_dir="/sdcard/Android/data/${package_name}/files/game.previous"

if [ ! -f "${retail_dir}/config/main_init.cfg" ] ||
   [ ! -f "${retail_dir}/resources.cfg" ]; then
    printf 'The supplied directory is not a complete Amnesia installation: %s\n' \
        "${retail_dir}" >&2
    exit 1
fi

if [ -z "${apk_path}" ]; then
    script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
    source_root=$(CDPATH= cd -- "${script_dir}/../../.." && pwd)
    apk_path="${source_root}/build/android/Amnesia-debug-arm64-v8a.apk"
fi
if [ ! -f "${apk_path}" ]; then
    printf 'APK not found: %s\n' "${apk_path}" >&2
    exit 1
fi
if ! command -v adb >/dev/null 2>&1; then
    printf 'adb is required to install and copy the game data.\n' >&2
    exit 1
fi

adb get-state >/dev/null
adb install -r "${apk_path}"

# Let the launcher establish both app-owned directories without opening the
# system folder picker during an automated debug deployment.
adb shell am start -W -n "${package_name}/${activity_name}" \
    --ez hpl2.prepare_only true >/dev/null
adb shell am force-stop "${package_name}"

stream_retail_tree()
{
    (
        cd "${retail_dir}"
        find . -type f \
            ! -iname '*.exe' ! -iname '*.dll' ! -iname '*.so' \
            ! -iname '*.dylib' ! -iname '*.bin' ! -iname '*.a' \
            ! -iname '*.pdb' ! -iname '*.pdf' ! -iname '*.zip' \
            ! -iname '*.rar' ! -iname '*.7z' ! -iname '*.tar' \
            ! -iname '*.gz' ! -iname '*.bz2' ! -iname '*.xz' \
            ! -iname '*.appimage' ! -iname '*.bat' ! -iname '*.sh' \
            -print0 | \
            tar -c -f - --null --no-recursion --files-from=-
    )
}

stream_retail_tree_checked()
{
    stream_dir=$(mktemp -d "${TMPDIR:-/tmp}/hpl2-android-stream.XXXXXX")
    stream_fifo="${stream_dir}/retail.tar"
    mkfifo "${stream_fifo}"

    stream_retail_tree >"${stream_fifo}" &
    stream_pid=$!
    set +e
    "$@" <"${stream_fifo}"
    receive_status=$?
    wait "${stream_pid}"
    stream_status=$?
    set -e
    rm -f "${stream_fifo}"
    rmdir "${stream_dir}"

    [ "${receive_status}" -eq 0 ] && [ "${stream_status}" -eq 0 ]
}

prepare_private_staging()
{
    if ! private_tree_is_valid "${private_data_dir}" &&
       private_tree_is_valid "${private_backup_dir}"; then
        adb shell run-as "${package_name}" rm -rf "${private_data_dir}" \
            >/dev/null 2>&1 || return 1
        adb shell run-as "${package_name}" mv "${private_backup_dir}" \
            "${private_data_dir}" >/dev/null 2>&1 || return 1
    elif ! adb shell run-as "${package_name}" test -e "${private_data_dir}" \
             >/dev/null 2>&1 &&
         adb shell run-as "${package_name}" test -e "${private_backup_dir}" \
             >/dev/null 2>&1; then
        adb shell run-as "${package_name}" mv "${private_backup_dir}" \
            "${private_data_dir}" >/dev/null 2>&1 || return 1
    fi
    adb shell run-as "${package_name}" rm -rf "${private_staging_dir}" \
        >/dev/null 2>&1 &&
        adb shell run-as "${package_name}" mkdir -p "${private_staging_dir}" \
            >/dev/null 2>&1
}

private_tree_is_valid()
{
    adb shell run-as "${package_name}" test -f "$1/resources.cfg" \
        >/dev/null 2>&1 &&
        adb shell run-as "${package_name}" test -f \
            "$1/config/main_init.cfg" >/dev/null 2>&1
}

promote_private_staging()
{
    private_had_active=0
    adb shell run-as "${package_name}" rm -rf "${private_backup_dir}" \
        >/dev/null 2>&1 || return 1
    if adb shell run-as "${package_name}" test -e "${private_data_dir}" \
        >/dev/null 2>&1; then
        adb shell run-as "${package_name}" mv "${private_data_dir}" \
            "${private_backup_dir}" >/dev/null 2>&1 || return 1
        private_had_active=1
    fi

    if adb shell run-as "${package_name}" mv "${private_staging_dir}" \
        "${private_data_dir}" >/dev/null 2>&1; then
        adb shell run-as "${package_name}" rm -rf "${private_backup_dir}" \
            >/dev/null 2>&1 || true
        return 0
    else
        promote_status=$?
    fi

    if [ "${private_had_active}" -eq 1 ] &&
       ! adb shell run-as "${package_name}" test -e "${private_data_dir}" \
           >/dev/null 2>&1; then
        adb shell run-as "${package_name}" mv "${private_backup_dir}" \
            "${private_data_dir}" >/dev/null 2>&1 || true
    fi
    return "${promote_status}"
}

prepare_external_staging()
{
    if ! external_tree_is_valid "${external_data_dir}" &&
       external_tree_is_valid "${external_backup_dir}"; then
        adb shell rm -rf "${external_data_dir}" >/dev/null 2>&1 || return 1
        adb shell mv "${external_backup_dir}" "${external_data_dir}" \
            >/dev/null 2>&1 || return 1
    elif ! adb shell test -e "${external_data_dir}" >/dev/null 2>&1 &&
         adb shell test -e "${external_backup_dir}" >/dev/null 2>&1; then
        adb shell mv "${external_backup_dir}" "${external_data_dir}" \
            >/dev/null 2>&1 || return 1
    fi
    adb shell rm -rf "${external_staging_dir}" >/dev/null 2>&1 &&
        adb shell mkdir -p "${external_staging_dir}" >/dev/null 2>&1
}

external_tree_is_valid()
{
    adb shell test -f "$1/resources.cfg" >/dev/null 2>&1 &&
        adb shell test -f "$1/config/main_init.cfg" >/dev/null 2>&1
}

promote_external_staging()
{
    external_had_active=0
    adb shell rm -rf "${external_backup_dir}" >/dev/null 2>&1 || return 1
    if adb shell test -e "${external_data_dir}" >/dev/null 2>&1; then
        adb shell mv "${external_data_dir}" "${external_backup_dir}" \
            >/dev/null 2>&1 || return 1
        external_had_active=1
    fi

    if adb shell mv "${external_staging_dir}" "${external_data_dir}" \
        >/dev/null 2>&1; then
        adb shell rm -rf "${external_backup_dir}" >/dev/null 2>&1 || true
        return 0
    else
        promote_status=$?
    fi

    if [ "${external_had_active}" -eq 1 ] &&
       ! adb shell test -e "${external_data_dir}" >/dev/null 2>&1; then
        adb shell mv "${external_backup_dir}" "${external_data_dir}" \
            >/dev/null 2>&1 || true
    fi
    return "${promote_status}"
}

if prepare_private_staging &&
   stream_retail_tree_checked adb shell run-as "${package_name}" \
       tar -xf - -C "${private_staging_dir}" &&
   adb shell run-as "${package_name}" test -f \
       "${private_staging_dir}/resources.cfg" >/dev/null 2>&1 &&
   adb shell run-as "${package_name}" test -f \
       "${private_staging_dir}/config/main_init.cfg" >/dev/null 2>&1 &&
   promote_private_staging; then
    device_data_dir="private app storage (${private_data_dir})"
else
    adb shell run-as "${package_name}" rm -rf "${private_staging_dir}" \
        >/dev/null 2>&1 || true
    printf 'Private debug deployment was unavailable; checking external app storage.\n' >&2
    if ! prepare_external_staging ||
       ! adb shell touch "${external_staging_dir}/.hpl2-write-test" \
           >/dev/null 2>&1; then
        printf '%s\n' \
            'Could not access either app-owned data directory. Deploy a debuggable APK and ensure run-as is enabled.' >&2
        exit 1
    fi
    adb shell rm "${external_staging_dir}/.hpl2-write-test"
    if ! stream_retail_tree_checked adb shell tar -xf - -C \
        "${external_staging_dir}"; then
        adb shell rm -rf "${external_staging_dir}" >/dev/null 2>&1 || true
        printf 'Retail data transfer failed for %s\n' "${external_data_dir}" >&2
        exit 1
    fi
    if ! adb shell test -f "${external_staging_dir}/resources.cfg" ||
       ! adb shell test -f \
           "${external_staging_dir}/config/main_init.cfg" ||
       ! promote_external_staging; then
        adb shell rm -rf "${external_staging_dir}" >/dev/null 2>&1 || true
        printf 'Retail data verification failed in %s\n' "${external_data_dir}" >&2
        exit 1
    fi
    device_data_dir=${external_data_dir}
fi

adb shell am start -n "${package_name}/${activity_name}"

printf 'Game data: %s\n' "${device_data_dir}"
printf 'Logs: adb logcat -s SDL HPL2 Amnesia AndroidRuntime\n'
