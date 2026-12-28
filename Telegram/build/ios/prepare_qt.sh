#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
source "$root/Telegram/build/ios/env.sh"

patches="$root/Telegram/ThirdParty/patches"
ios_patches="$root/Telegram/build/ios/qt_patches"
qt_src="$TELE_IOS_SRC/qt_$QT"
marks="$TELE_IOS_LIBS/marks"
builds="$TELE_IOS_ROOT/build/qt"
lock="$TELE_IOS_SRC/.qt-sources.lock"
mkdir -p "$TELE_IOS_SRC" "$marks" "$builds" "$TELE_IOS_LOGS"

digest() {
	find "$@" -type f -name '*.patch' -print0 | sort -z | xargs -0 cat | shasum | cut -d' ' -f1
}

common="$(digest "$patches/qtbase_$QT" "$patches/qtsvg_$QT" "$patches/libwebp.patch")"
patched="$common $(digest "$ios_patches")"

get() {
	[ -d "$TELE_IOS_SRC/$3" ] || git -c advice.detachedHead=false clone -q --depth 1 -b "$1" "$2" "$TELE_IOS_SRC/$3"
}

apply() {
	find "$2" -type f -name '*.patch' -print0 | sort -z | xargs -0 git -C "$1" apply
}

sources() {
	until mkdir "$lock" 2>/dev/null; do sleep 1; done
	trap 'rmdir "$lock"' EXIT
	get v1.6.0 https://github.com/webmproject/libwebp.git libwebp
	get lcms2.20 https://github.com/mm2/Little-CMS.git liblcms2
	if [ ! -f "$qt_src/qtbase/CMakeLists.txt" ]; then
		get "v$QT" https://github.com/qt/qt5.git "qt_$QT"
		git -C "$qt_src" submodule update --init --recursive --depth 1 qtbase qtimageformats qtshadertools qtsvg
	fi
	if [ "$(cat "$marks/qt-patched" 2>/dev/null)" != "$patched" ]; then
		git -C "$TELE_IOS_SRC/libwebp" checkout -q -f
		git -C "$TELE_IOS_SRC/libwebp" apply "$patches/libwebp.patch"
		local module
		for module in qtbase qtsvg; do
			git -C "$qt_src/$module" checkout -q -f
			git -C "$qt_src/$module" clean -q -f -d
			apply "$qt_src/$module" "$patches/${module}_$QT"
		done
		apply "$qt_src/qtbase" "$ios_patches"
		sed -i.bak 's/tqtc-//' "$qt_src"/{qtimageformats,qtsvg}/dependencies.yaml
		echo "$patched" > "$marks/qt-patched"
	fi
	rmdir "$lock"
	trap - EXIT
}

deployment() {
	if [ "$TELE_SDK" = host ]; then echo 15.0; else echo "$TELE_IOS_MIN"; fi
}

webp() {
	local system=()
	[ "$TELE_SDK" = host ] || system=(-D CMAKE_SYSTEM_NAME=iOS)
	CFLAGS=-Werror=unguarded-availability-new cmake -S "$TELE_IOS_SRC/libwebp" -B "$builds/$TELE_SDK/libwebp" \
		${system[@]+"${system[@]}"} \
		-D CMAKE_BUILD_TYPE=Release \
		-D CMAKE_INSTALL_PREFIX="$USED_PREFIX" \
		-D CMAKE_OSX_SYSROOT="$SDKROOT" \
		-D CMAKE_OSX_ARCHITECTURES=arm64 \
		-D CMAKE_OSX_DEPLOYMENT_TARGET="$(deployment)" \
		-D CMAKE_IGNORE_PREFIX_PATH="/opt/homebrew;/usr/local" \
		-D CMAKE_MAKE_PROGRAM="$(command -v ninja)" \
		-D BUILD_SHARED_LIBS=OFF \
		-D WEBP_BUILD_ANIM_UTILS=OFF \
		-D WEBP_BUILD_CWEBP=OFF \
		-D WEBP_BUILD_DWEBP=OFF \
		-D WEBP_BUILD_GIF2WEBP=OFF \
		-D WEBP_BUILD_IMG2WEBP=OFF \
		-D WEBP_BUILD_VWEBP=OFF \
		-D WEBP_BUILD_WEBPMUX=OFF \
		-D WEBP_BUILD_WEBPINFO=OFF \
		-D WEBP_BUILD_EXTRAS=OFF
	cmake --build "$builds/$TELE_SDK/libwebp"
	cmake --install "$builds/$TELE_SDK/libwebp"
}

lcms2() {
	local cross="$builds/$TELE_SDK/meson.txt"
	mkdir -p "$builds/$TELE_SDK"
	cat > "$cross" <<END
[binaries]
c = ['ccache', 'clang']
cpp = ['ccache', 'clang++']
ar = 'ar'
strip = 'strip'
[built-in options]
c_args = ['-target', '$TELE_TRIPLE', '-isysroot', '$SDKROOT']
cpp_args = ['-target', '$TELE_TRIPLE', '-isysroot', '$SDKROOT']
c_link_args = ['-target', '$TELE_TRIPLE', '-isysroot', '$SDKROOT']
cpp_link_args = ['-target', '$TELE_TRIPLE', '-isysroot', '$SDKROOT']
[host_machine]
system = 'darwin'
cpu_family = 'aarch64'
cpu = 'arm64'
endian = 'little'
END
	rm -rf "$builds/$TELE_SDK/liblcms2"
	meson setup \
		--cross-file "$cross" \
		--prefix "$USED_PREFIX" \
		--libdir lib \
		--default-library=static \
		--buildtype=minsize \
		-Dtests=disabled -Djpeg=disabled -Dtiff=disabled \
		"$builds/$TELE_SDK/liblcms2" "$TELE_IOS_SRC/liblcms2"
	meson compile -C "$builds/$TELE_SDK/liblcms2"
	meson install -C "$builds/$TELE_SDK/liblcms2"
}

qt() {
	local file
	for file in lib/libjpeg.a include/jpeglib.h; do
		[ -f "$USED_PREFIX/$file" ] || { echo "mozjpeg must be installed first: $USED_PREFIX/$file" >&2; exit 1; }
	done
	local platform roots=()
	if [ "$TELE_SDK" = host ]; then
		platform=(-platform macx-clang -opengl desktop)
	else
		platform=(-platform macx-ios-clang -sdk "$TELE_SDK" -opengl es2
			-qt-host-path "$TELE_IOS_LIBS/host/local/Qt-$QT")
		roots=(-DCMAKE_FIND_ROOT_PATH="$USED_PREFIX")
	fi
	if [ ! -f "$builds/$TELE_SDK/qt/build.ninja" ] \
		|| [ "$(cat "$builds/$TELE_SDK/qt/tele_cpu_flags" 2>/dev/null)" != "$TELE_CPU_FLAGS" ]; then
		rm -rf "$builds/$TELE_SDK/qt"
	fi
	mkdir -p "$builds/$TELE_SDK/qt"
	(
		cd "$builds/$TELE_SDK/qt"
		export PKG_CONFIG_LIBDIR="$USED_PREFIX/lib/pkgconfig"
		[ -f build.ninja ] || "$qt_src/configure" -prefix "$USED_PREFIX/Qt-$QT" \
			-release \
			-opensource \
			-confirm-license \
			-static \
			-no-framework \
			-nomake examples \
			-nomake tests \
			-no-openssl \
			-securetransport \
			-system-webp \
			-system-libjpeg \
			-system-zlib \
			-I "$USED_PREFIX/include" \
			-no-feature-futimens \
			-no-feature-brotli \
			-no-feature-cxx17_filesystem \
			"${platform[@]}" -- \
			${roots[@]+"${roots[@]}"} \
			-DCMAKE_C_FLAGS="$TELE_CPU_FLAGS" \
			-DCMAKE_CXX_FLAGS="$TELE_CPU_FLAGS" \
			-DCMAKE_OBJC_FLAGS="$TELE_CPU_FLAGS" \
			-DCMAKE_OBJCXX_FLAGS="$TELE_CPU_FLAGS" \
			-DCMAKE_OSX_ARCHITECTURES=arm64 \
			-DCMAKE_OSX_SYSROOT="$SDKROOT" \
			-DCMAKE_OSX_DEPLOYMENT_TARGET="$(deployment)" \
			-DCMAKE_PREFIX_PATH="$USED_PREFIX" \
			-DCMAKE_IGNORE_PREFIX_PATH="/opt/homebrew;/usr/local" \
			-DCMAKE_MAKE_PROGRAM="$(command -v ninja)" \
			-DQT_SYNC_HEADERS_AT_CONFIGURE_TIME=ON
		echo "$TELE_CPU_FLAGS" > tele_cpu_flags
		cmake --build . --parallel "$JOBS"
		cmake --install .
	)
}

stage() {
	local mark="$marks/$TELE_SDK-$1"
	local want="$common"
	[ "$TELE_SDK" = host ] || [ "$1" != qt ] || want="$patched${TELE_CPU_FLAGS:+ $TELE_CPU_FLAGS}"
	if [ "$(cat "$mark" 2>/dev/null)" = "$want" ]; then
		echo "$TELE_SDK $1: done already"
		return
	fi
	echo "$TELE_SDK $1: start $(date +%T)"
	"$1"
	echo "$want" > "$mark"
	echo "$TELE_SDK $1: finished $(date +%T)"
}

only="${TELE_QT_STAGES:-webp lcms2 qt}"
sources
for sdk in "$@"; do
	tele_ios_target "$sdk"
	for name in $only; do stage "$name"; done
done
