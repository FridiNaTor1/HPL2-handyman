#!/bin/sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo_root=$(CDPATH= cd -- "$script_dir/../../.." && pwd)
vita_sdk_root=${VITASDK:-${HPL2_VITASDK_ROOT:-}}
vita_build_dir=${VITA_BUILD_DIR:-$repo_root/build/vita}
vita_build_variant=${HPL2_VITA_BUILD_VARIANT:-release}
vita_shader_cache_dir=${HPL2_VITA_CANONICAL_SHADER_CACHE_DIR:-}
vita_standalone_gxm=OFF
vita_devlink=OFF
vita_devlink_host=${HPL2_VITA_DEVLINK_HOST:-}
vita_devlink_port=${HPL2_VITA_DEVLINK_PORT:-27312}
vita_devlink_token=${HPL2_VITA_DEVLINK_TOKEN:-}
vita_forward_scene_cdram=${HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT:-OFF}
vita_forward_scene_color_cdram=${HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT:-OFF}
vita_forward_scene_depth_cdram=${HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT:-OFF}
vita_scene_width_set=0
vita_scene_height_set=0
if [ "${HPL2_VITA_FORWARD_SCENE_WIDTH+x}" = x ]; then
	vita_scene_width_set=1
fi
if [ "${HPL2_VITA_FORWARD_SCENE_HEIGHT+x}" = x ]; then
	vita_scene_height_set=1
fi

if [ "$vita_scene_width_set" -ne "$vita_scene_height_set" ]; then
	echo "HPL2_VITA_FORWARD_SCENE_WIDTH and HPL2_VITA_FORWARD_SCENE_HEIGHT must be set together." >&2
	exit 2
fi
case "$vita_forward_scene_cdram" in
	ON|OFF) ;;
	*)
		echo "HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT must be ON or OFF." >&2
		exit 2
		;;
esac
case "$vita_forward_scene_color_cdram" in
	ON|OFF) ;;
	*)
		echo "HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT must be ON or OFF." >&2
		exit 2
		;;
esac
case "$vita_forward_scene_depth_cdram" in
	ON|OFF) ;;
	*)
		echo "HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT must be ON or OFF." >&2
		exit 2
		;;
esac
if [ "$vita_forward_scene_cdram" = ON ]; then
	if [ "$vita_forward_scene_color_cdram" = ON ] ||
		[ "$vita_forward_scene_depth_cdram" = ON ]; then
		echo "The combined Vita scene CDRAM experiment cannot be mixed with a selective experiment." >&2
		exit 2
	fi
fi
if [ "$vita_forward_scene_color_cdram" = ON ] &&
	[ "$vita_forward_scene_depth_cdram" = ON ]; then
	echo "The selective Vita scene CDRAM experiments are mutually exclusive; use HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT=ON to select both scene targets." >&2
	exit 2
fi
if [ "$vita_scene_width_set" -eq 0 ]; then
	vita_scene_width=480
	vita_scene_height=272
else
	vita_scene_width=$HPL2_VITA_FORWARD_SCENE_WIDTH
	vita_scene_height=$HPL2_VITA_FORWARD_SCENE_HEIGHT
fi

case "$vita_scene_width" in
	[1-9]|[1-9][0-9]|[1-9][0-9][0-9]) ;;
	*)
		echo "HPL2_VITA_FORWARD_SCENE_WIDTH must be a positive decimal integer no greater than 960." >&2
		exit 2
		;;
esac
case "$vita_scene_height" in
	[1-9]|[1-9][0-9]|[1-9][0-9][0-9]) ;;
	*)
		echo "HPL2_VITA_FORWARD_SCENE_HEIGHT must be a positive decimal integer no greater than 544." >&2
		exit 2
		;;
esac
if [ "$vita_scene_width" -gt 960 ] || [ "$vita_scene_height" -gt 544 ]; then
	echo "The Vita forward scene extent must not exceed the 960x544 display." >&2
	exit 2
fi
vita_scene_aspect_error=$((vita_scene_width * 17 - vita_scene_height * 30))
if [ "$vita_scene_aspect_error" -lt 0 ]; then
	vita_scene_aspect_error=$((-vita_scene_aspect_error))
fi
if [ "$vita_scene_aspect_error" -gt 15 ]; then
	echo "The Vita forward scene extent must preserve the 30:17 display aspect within half a pixel." >&2
	exit 2
fi

case "$vita_build_variant" in
	release)
		vita_cmake_build_type=Release
		vita_debug_diagnostics=OFF
		vita_package_flavor=release
		vita_runtime_shader_compiler=OFF
		vita_vpk_name=Amnesia-Vita-01.50.vpk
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
	diagnostics)
		# Hardware profiling build: match Release's -O3 code generation so the
		# measurements describe the build players receive, while retaining DWARF
		# in the local ELF for core-dump resolution. It consumes the same complete
		# native-GXM catalog and never needs the runtime compiler on the Vita.
		vita_cmake_build_type=Release
		vita_release_c_flags='-O3 -g -DNDEBUG'
		vita_release_cxx_flags='-O3 -g -DNDEBUG'
		vita_debug_diagnostics=ON
		vita_package_flavor=preview
		vita_runtime_shader_compiler=OFF
		vita_devlink=ON
		vita_vpk_name=Amnesia-Vita-Debug-Preview.vpk
		vita_cmake_source_dir="$repo_root/amnesia/src/vita"
		vita_artifact_dir="$vita_build_dir/amnesia/game"
		if [ -z "$vita_shader_cache_dir" ]; then
			vita_shader_cache_dir="$repo_root/amnesia/src/game/platform/vita/gxm-shader-cache-v1"
		fi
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
		echo "HPL2_VITA_BUILD_VARIANT must be 'release', 'diagnostics', 'preview', 'gxm-smoke', or 'gxm-runtime-cg-draw'." >&2
		exit 2
		;;
esac

if [ -z "$vita_sdk_root" ] || [ ! -f "$vita_sdk_root/share/vita.toolchain.cmake" ]; then
	echo "Set VITASDK (or HPL2_VITASDK_ROOT) to an installed VitaSDK root." >&2
	exit 2
fi

if [ "$vita_standalone_gxm" = OFF ]; then
	if [ "$vita_devlink" = ON ]; then
		if [ -z "$vita_devlink_host" ]; then
			echo "Set HPL2_VITA_DEVLINK_HOST to the diagnostics PC's LAN IPv4 address." >&2
			exit 2
		fi
		mkdir -p "$vita_build_dir"
		vita_devlink_token_file="$vita_build_dir/devlink-token.txt"
		if [ -z "$vita_devlink_token" ] && [ -f "$vita_devlink_token_file" ]; then
			vita_devlink_token=$(tr -d '[:space:]' < "$vita_devlink_token_file")
		fi
		if [ -z "$vita_devlink_token" ]; then
			vita_devlink_token=$(od -An -N16 -tx1 /dev/urandom | tr -d ' \n')
		fi
		case "$vita_devlink_token" in
			*[!0-9a-fA-F]*|'')
				echo "HPL2_VITA_DEVLINK_TOKEN must contain hexadecimal characters." >&2
				exit 2
				;;
		esac
		if [ "${#vita_devlink_token}" -lt 32 ]; then
			echo "HPL2_VITA_DEVLINK_TOKEN must be at least 32 hex characters." >&2
			exit 2
		fi
		(umask 077; printf '%s\n' "$vita_devlink_token" > "$vita_devlink_token_file")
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
fi

export VITASDK="$vita_sdk_root"
export PATH="$vita_sdk_root/bin:$PATH"

set -- cmake -S "$vita_cmake_source_dir" -B "$vita_build_dir" -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE="$vita_sdk_root/share/vita.toolchain.cmake" \
	-DCMAKE_BUILD_TYPE="$vita_cmake_build_type"
if [ "${vita_release_c_flags+x}" = x ]; then
	set -- "$@" \
		"-DCMAKE_C_FLAGS_RELEASE=$vita_release_c_flags" \
		"-DCMAKE_CXX_FLAGS_RELEASE=$vita_release_cxx_flags"
fi
if [ "$vita_standalone_gxm" = OFF ]; then
	set -- "$@" \
		-DHPL2_VITA_DEBUG_DIAGNOSTICS="$vita_debug_diagnostics" \
		-DHPL2_VITA_DEVLINK="$vita_devlink" \
		-DHPL2_VITA_DEVLINK_HOST="$vita_devlink_host" \
		-DHPL2_VITA_DEVLINK_PORT="$vita_devlink_port" \
		-DHPL2_VITA_DEVLINK_TOKEN="$vita_devlink_token" \
		-DHPL2_VITA_PACKAGE_FLAVOR="$vita_package_flavor" \
		-DHPL2_VITA_RUNTIME_SHADER_COMPILER="$vita_runtime_shader_compiler" \
		-DHPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT="$vita_forward_scene_cdram" \
		-DHPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT="$vita_forward_scene_color_cdram" \
		-DHPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT="$vita_forward_scene_depth_cdram" \
		-DHPL2_VITA_FORWARD_SCENE_WIDTH="$vita_scene_width" \
		-DHPL2_VITA_FORWARD_SCENE_HEIGHT="$vita_scene_height"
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

if [ "$vita_devlink" = ON ]; then
	# The game cannot replace its read-only app0: while it is running. Build the
	# small, separately installed promoter helper beside every diagnostics VPK;
	# it is needed only once on a developer Vita for subsequent `deploy` calls.
	vita_dev_updater_build_dir="$vita_build_dir/dev-updater"
	cmake -S "$repo_root/amnesia/src/vita/dev-updater" \
		-B "$vita_dev_updater_build_dir" -G Ninja \
		-DCMAKE_TOOLCHAIN_FILE="$vita_sdk_root/share/vita.toolchain.cmake" \
		-DCMAKE_BUILD_TYPE=RelWithDebInfo
	cmake --build "$vita_dev_updater_build_dir" \
		--target Amnesia-Vita-Dev-Updater.vpk-vpk
fi

echo "VPK: $vita_artifact_dir/$vita_vpk_name"
if [ "$vita_devlink" = ON ]; then
	echo "Devlink: $vita_devlink_host:$vita_devlink_port"
	echo "Devlink token: $vita_devlink_token_file"
	echo "Devlink updater VPK: $vita_dev_updater_build_dir/Amnesia-Vita-Dev-Updater.vpk"
fi
