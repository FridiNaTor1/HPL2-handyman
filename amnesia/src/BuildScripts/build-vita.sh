#!/bin/sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo_root=$(CDPATH= cd -- "$script_dir/../../.." && pwd)
vita_sdk_root=${VITASDK:-${HPL2_VITASDK_ROOT:-}}
vita_build_dir=${VITA_BUILD_DIR:-$repo_root/build/vita}
vita_build_variant=${HPL2_VITA_BUILD_VARIANT:-release}

case "$vita_build_variant" in
	release)
		vita_cmake_build_type=Release
		vita_debug_diagnostics=OFF
		vita_package_flavor=release
		vita_vpk_name=Amnesia-Vita-00.10.vpk
		;;
	preview)
		vita_cmake_build_type=RelWithDebInfo
		vita_debug_diagnostics=ON
		vita_package_flavor=preview
		vita_vpk_name=Amnesia-Vita-Debug-Preview.vpk
		;;
	*)
		echo "HPL2_VITA_BUILD_VARIANT must be 'release' or 'preview'." >&2
		exit 2
		;;
esac

if [ -z "$vita_sdk_root" ] || [ ! -f "$vita_sdk_root/share/vita.toolchain.cmake" ]; then
	echo "Set VITASDK (or HPL2_VITASDK_ROOT) to an installed VitaSDK root." >&2
	exit 2
fi

for required_file in \
	"$vita_sdk_root/arm-vita-eabi/lib/libSDL2.a" \
	"$vita_sdk_root/arm-vita-eabi/lib/libopenal.a" \
	"$vita_sdk_root/arm-vita-eabi/lib/libtheoradec.a"; do
	if [ ! -f "$required_file" ]; then
		echo "Missing VitaSDK dependency: $required_file" >&2
		exit 2
	fi
done

export VITASDK="$vita_sdk_root"
export PATH="$vita_sdk_root/bin:$PATH"

set -- cmake -S "$repo_root/amnesia/src/vita" -B "$vita_build_dir" -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE="$vita_sdk_root/share/vita.toolchain.cmake" \
	-DCMAKE_BUILD_TYPE="$vita_cmake_build_type" \
	-DHPL2_VITA_DEBUG_DIAGNOSTICS="$vita_debug_diagnostics" \
	-DHPL2_VITA_PACKAGE_FLAVOR="$vita_package_flavor"
vendor_root="$repo_root/third-party"
if [ -d "$vendor_root" ]; then
	# Corresponding Source releases carry the exact FetchContent trees here so
	# rebuilding and LGPL relinking do not depend on mutable network services.
	for vendor_mapping in \
		HPL2_VITA_PNG=libpng-1.6.58 \
		HPL2_VITASHARK_SOURCE=vitaShaRK-v1.5 \
		HPL2_VITAGL_SOURCE=vitaGL-3dddc43 \
		HPL2_VITA_DEVIL_SOURCE=DevIL-1.8.0 \
		HPL2_LEGACY_DEPENDENCIES=hpl2-legacy-dependencies \
		HPL2_MODERN_ANGELSCRIPT=AngelScript-2.35.1; do
		vendor_variable=${vendor_mapping%%=*}
		vendor_directory=${vendor_mapping#*=}
		if [ ! -d "$vendor_root/$vendor_directory" ]; then
			echo "Incomplete vendored source release: $vendor_directory" >&2
			exit 2
		fi
		set -- "$@" \
			"-DFETCHCONTENT_SOURCE_DIR_${vendor_variable}=$vendor_root/$vendor_directory"
	done
fi
"$@"
cmake --build "$vita_build_dir" \
	--target "$vita_vpk_name-vpk"

echo "VPK: $vita_build_dir/amnesia/game/$vita_vpk_name"
