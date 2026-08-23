#!/bin/sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo_root=$(CDPATH= cd -- "$script_dir/../../.." && pwd)
vita_sdk_root=${VITASDK:-${HPL2_VITASDK_ROOT:-}}
vita_build_dir=${VITA_BUILD_DIR:-$repo_root/build/vita}
vita_build_variant=${HPL2_VITA_BUILD_VARIANT:-release}
vita_shader_cache_dir=${HPL2_VITA_CANONICAL_SHADER_CACHE_DIR:-}
vita_standalone_gxm=OFF

case "$vita_build_variant" in
	release)
		vita_cmake_build_type=Release
		vita_debug_diagnostics=OFF
		vita_package_flavor=release
		vita_runtime_shader_compiler=OFF
		vita_vpk_name=Amnesia-Vita-00.90.vpk
		vita_cmake_source_dir="$repo_root/amnesia/src/vita"
		vita_artifact_dir="$vita_build_dir/amnesia/game"
		;;
	preview)
		vita_cmake_build_type=RelWithDebInfo
		vita_debug_diagnostics=ON
		vita_package_flavor=preview
		vita_runtime_shader_compiler=ON
		vita_vpk_name=Amnesia-Vita-Debug-Preview.vpk
		vita_cmake_source_dir="$repo_root/amnesia/src/vita"
		vita_artifact_dir="$vita_build_dir/amnesia/game"
		;;
	gxm-smoke)
		vita_cmake_build_type=Release
		vita_standalone_gxm=ON
		vita_vpk_name=Amnesia-Vita-GXM-Smoke.vpk
		vita_cmake_source_dir="$repo_root/amnesia/src/vita/gxm-smoke"
		vita_artifact_dir="$vita_build_dir"
		vita_gxm_smoke_frame_limit=${HPL2_VITA_GXM_SMOKE_FRAME_LIMIT:-0}
		vita_gxm_smoke_teardown_level=${HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL:-3}
		;;
	gxm-runtime-cg-draw)
		vita_cmake_build_type=Release
		vita_standalone_gxm=ON
		vita_vpk_name=Amnesia-Vita-GXM-Runtime-Cg-Draw.vpk
		vita_cmake_source_dir="$repo_root/amnesia/src/vita/gxm-runtime-cg-draw"
		vita_artifact_dir="$vita_build_dir"
		;;
	*)
		echo "HPL2_VITA_BUILD_VARIANT must be 'release', 'preview', 'gxm-smoke', or 'gxm-runtime-cg-draw'." >&2
		exit 2
		;;
esac

if [ -z "$vita_sdk_root" ] || [ ! -f "$vita_sdk_root/share/vita.toolchain.cmake" ]; then
	echo "Set VITASDK (or HPL2_VITASDK_ROOT) to an installed VitaSDK root." >&2
	exit 2
fi

if [ "$vita_standalone_gxm" = OFF ]; then
	for required_file in \
		"$vita_sdk_root/arm-vita-eabi/lib/libSDL2.a" \
		"$vita_sdk_root/arm-vita-eabi/lib/libopenal.a" \
		"$vita_sdk_root/arm-vita-eabi/lib/libtheoradec.a"; do
		if [ ! -f "$required_file" ]; then
			echo "Missing VitaSDK dependency: $required_file" >&2
			exit 2
		fi
	done
fi

export VITASDK="$vita_sdk_root"
export PATH="$vita_sdk_root/bin:$PATH"

set -- cmake -S "$vita_cmake_source_dir" -B "$vita_build_dir" -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE="$vita_sdk_root/share/vita.toolchain.cmake" \
	-DCMAKE_BUILD_TYPE="$vita_cmake_build_type"
if [ "$vita_standalone_gxm" = OFF ]; then
	set -- "$@" \
		-DHPL2_VITA_DEBUG_DIAGNOSTICS="$vita_debug_diagnostics" \
		-DHPL2_VITA_PACKAGE_FLAVOR="$vita_package_flavor" \
		-DHPL2_VITA_RUNTIME_SHADER_COMPILER="$vita_runtime_shader_compiler"
	if [ -n "$vita_shader_cache_dir" ]; then
		set -- "$@" \
			-DHPL2_VITA_CANONICAL_SHADER_CACHE_DIR="$vita_shader_cache_dir"
	fi
elif [ "$vita_build_variant" = gxm-smoke ]; then
	set -- "$@" \
		-DHPL2_VITA_GXM_SMOKE_FRAME_LIMIT="$vita_gxm_smoke_frame_limit" \
		-DHPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL="$vita_gxm_smoke_teardown_level"
fi
vendor_root="$repo_root/third-party"
if [ "$vita_standalone_gxm" = OFF ] && [ -d "$vendor_root" ]; then
	# Corresponding Source releases carry the exact FetchContent trees here so
	# rebuilding and LGPL relinking do not depend on mutable network services.
	vita_vendor_mappings="
		HPL2_VITA_PNG=libpng-1.6.58
		HPL2_VITA_DEVIL_SOURCE=DevIL-1.8.0
		HPL2_LEGACY_DEPENDENCIES=hpl2-legacy-dependencies
		HPL2_MODERN_ANGELSCRIPT=AngelScript-2.35.1"
	if [ "$vita_runtime_shader_compiler" = ON ]; then
		vita_vendor_mappings="$vita_vendor_mappings
			HPL2_VITASHARK_SOURCE=vitaShaRK-v1.5"
	fi
	for vendor_mapping in $vita_vendor_mappings; do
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

echo "VPK: $vita_artifact_dir/$vita_vpk_name"
