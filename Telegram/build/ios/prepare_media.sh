#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
source "$root/Telegram/build/ios/env.sh"
patches="$root/Telegram/ThirdParty/patches"
recipes="$root/Telegram/build/prepare/prepare.py"

stages=(dav1d openh264 libvpx libavif libjxl regex ffmpeg libheif)

if [ $# -eq 0 ]; then
	set -- iphoneos iphonesimulator
fi

hash_key() {
	shasum -a 256 | cut -d' ' -f1
}

revision() {
	case "$1" in
		dav1d) echo refs/tags/1.5.5 ;;
		openh264) echo refs/tags/v2.7.0 ;;
		libvpx) echo refs/tags/v1.14.1 ;;
		libavif) echo refs/tags/v1.4.2 ;;
		libjxl) echo refs/tags/v0.13.0 ;;
		brotli) echo refs/tags/v1.2.1 ;;
		regex) echo refs/tags/boost-1.92.0 ;;
		ffmpeg) echo b591b1fc0f69af869a2462963b96ef8aeeb456b6 ;;
		libheif) echo refs/tags/v1.23.7 ;;
	esac
}

repository() {
	case "$1" in
		dav1d) echo https://code.videolan.org/videolan/dav1d.git ;;
		openh264) echo https://github.com/cisco/openh264.git ;;
		libvpx) echo https://github.com/webmproject/libvpx.git ;;
		libavif) echo https://github.com/AOMediaCodec/libavif.git ;;
		libjxl) echo https://github.com/libjxl/libjxl.git ;;
		regex) echo https://github.com/boostorg/regex.git ;;
		ffmpeg) echo https://github.com/FFmpeg/FFmpeg.git ;;
		libheif) echo https://github.com/strukturag/libheif.git ;;
	esac
}

patch_files() {
	case "$1" in
		libvpx) ls "$patches"/libvpx/*.patch ;;
		libjxl) echo "$patches/libjxl.patch" ;;
		ffmpeg) ls "$patches"/ffmpeg/*.patch ;;
		libheif) echo "$patches/libheif.patch" ;;
	esac
}

source_key() {
	{
		revision "$1"
		[ "$1" != libjxl ] || revision brotli
		patch_files "$1" | while read -r file; do cat "$file"; done
		declare -f fetch_source checkout
	} | hash_key
}

checkout() {
	git -C "$1" fetch --depth 1 "$2" "$3"
	git -C "$1" -c advice.detachedHead=false checkout -f FETCH_HEAD
	git -C "$1" clean -fdx
}

fetch_source() {
	local name="$1" dir="$TELE_IOS_SRC/$1" file
	[ -d "$dir/.git" ] || git init -q "$dir"
	checkout "$dir" "$(repository "$name")" "$(revision "$name")"
	if [ "$name" = libjxl ]; then
		git -C "$dir" submodule update --init --force --depth 1 third_party/brotli third_party/highway third_party/skcms
		checkout "$dir/third_party/brotli" https://github.com/google/brotli.git "$(revision brotli)"
	fi
	patch_files "$name" | while read -r file; do
		git -C "$dir" apply "$file"
	done
}

ensure_source() {
	local name="$1" marker="$TELE_IOS_SRC/.ready-$1" key
	key="$(source_key "$name")"
	if [ -d "$TELE_IOS_SRC/$name" ] && [ "$(cat "$marker" 2>/dev/null)" = "$key" ]; then
		return
	fi
	rm -f "$marker"
	fetch_source "$name"
	echo "$key" > "$marker"
}

meson_build() {
	local name="$1" subsystem=ios
	shift
	[ "$TELE_SDK" = iphoneos ] || subsystem=ios-simulator
	rm -rf "$build"
	mkdir -p "$build"
	cat > "$build/cross.txt" <<END
[binaries]
c = ['ccache', 'clang', '-target', '$TELE_TRIPLE', '-isysroot', '$SDKROOT']
cpp = ['ccache', 'clang++', '-target', '$TELE_TRIPLE', '-isysroot', '$SDKROOT']
ar = 'ar'
strip = 'strip'
[host_machine]
system = 'ios'
subsystem = '$subsystem'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'
END
	meson setup \
		--cross-file "$build/cross.txt" \
		--prefix "$USED_PREFIX" \
		--libdir lib \
		--default-library=static \
		--buildtype=minsize \
		"$@" \
		"$build/out" "$TELE_IOS_SRC/$name"
	meson compile -C "$build/out"
	meson install -C "$build/out"
}

cmake_build() {
	local name="$1"
	shift
	rm -rf "$build"
	cmake -S "$TELE_IOS_SRC/$name" -B "$build" \
		-D CMAKE_BUILD_TYPE=MinSizeRel \
		-D CMAKE_SYSTEM_NAME=iOS \
		-D CMAKE_SYSTEM_PROCESSOR=arm64 \
		-D CMAKE_OSX_SYSROOT="$SDKROOT" \
		-D CMAKE_OSX_ARCHITECTURES=arm64 \
		-D CMAKE_OSX_DEPLOYMENT_TARGET="$TELE_IOS_MIN" \
		-D CMAKE_MACOSX_BUNDLE=OFF \
		-D CMAKE_FIND_ROOT_PATH="$USED_PREFIX" \
		-D CMAKE_INSTALL_PREFIX="$USED_PREFIX" \
		-D BUILD_SHARED_LIBS=OFF \
		"$@"
	cmake --build "$build"
	cmake --install "$build"
}

build_dav1d() {
	meson_build dav1d -Denable_tools=false -Denable_tests=false
}

build_openh264() {
	meson_build openh264 -Dtests=disabled
}

build_libvpx() {
	rm -rf "$build"
	mkdir -p "$build"
	(
		cd "$build"
		CC="ccache clang -target $TELE_TRIPLE" \
		CXX="ccache clang++ -target $TELE_TRIPLE" \
		LD="clang++ -target $TELE_TRIPLE" \
		"$TELE_IOS_SRC/libvpx/configure" \
			--prefix="$USED_PREFIX" \
			--target=arm64-darwin20-gcc \
			--disable-examples \
			--disable-unit-tests \
			--disable-tools \
			--disable-docs \
			--enable-vp8 \
			--enable-vp9 \
			--enable-webm-io \
			--size-limit=4096x4096
		make -j"$JOBS"
		make install
	)
}

build_libavif() {
	cmake_build libavif \
		-D AVIF_ENABLE_WERROR=OFF \
		-D AVIF_CODEC_DAV1D=SYSTEM \
		-D AVIF_LIBYUV=OFF
}

build_libjxl() {
	cmake_build libjxl \
		-D BUILD_TESTING=OFF \
		-D JPEGXL_ENABLE_FUZZERS=OFF \
		-D JPEGXL_ENABLE_DEVTOOLS=OFF \
		-D JPEGXL_ENABLE_TOOLS=OFF \
		-D JPEGXL_ENABLE_DOXYGEN=OFF \
		-D JPEGXL_ENABLE_MANPAGES=OFF \
		-D JPEGXL_ENABLE_EXAMPLES=OFF \
		-D JPEGXL_ENABLE_JNI=OFF \
		-D JPEGXL_ENABLE_SJPEG=OFF \
		-D JPEGXL_ENABLE_OPENEXR=OFF \
		-D JPEGXL_ENABLE_SKCMS=ON \
		-D JPEGXL_ENABLE_VIEWERS=OFF \
		-D JPEGXL_ENABLE_TCMALLOC=OFF \
		-D JPEGXL_ENABLE_PLUGINS=OFF \
		-D JPEGXL_ENABLE_COVERAGE=OFF \
		-D JPEGXL_WARNINGS_AS_ERRORS=OFF
}

build_regex() {
	mkdir -p "$TELE_IOS_LIBS/$TELE_SDK/regex"
	rsync -a --delete "$TELE_IOS_SRC/regex/include" "$TELE_IOS_LIBS/$TELE_SDK/regex/"
}

ffmpeg_options() {
	sed -n '/^    configureFFmpeg() {/,/^    }/p' "$recipes" \
		| grep -oE -- '--(enable|disable)-[a-z0-9_=-]+'
}

build_ffmpeg() {
	local clang="-target $TELE_TRIPLE -isysroot $SDKROOT" flags options
	flags="-Werror=unguarded-availability-new -I$USED_PREFIX/include"
	options="$(ffmpeg_options)"
	rm -rf "$build"
	mkdir -p "$build"
	(
		cd "$build"
		"$TELE_IOS_SRC/ffmpeg/configure" \
			--prefix="$USED_PREFIX" \
			--target-os=darwin \
			--arch=arm64 \
			--cc="ccache clang $clang" \
			--cxx="ccache clang++ $clang" \
			--ld="clang $clang" \
			--host-cc="env SDKROOT=$(xcrun --sdk macosx --show-sdk-path) clang" \
			--extra-cflags="$flags" \
			--extra-cxxflags="$flags" \
			--extra-ldflags="$USED_PREFIX/lib/libopus.a -lc++" \
			$options
		make -j"$JOBS"
		make install-libs install-headers
	)
}

build_libheif() {
	cmake_build libheif \
		-D BUILD_DOCUMENTATION=OFF \
		-D BUILD_TESTING=OFF \
		-D ENABLE_PLUGIN_LOADING=OFF \
		-D WITH_GDK_PIXBUF=OFF \
		-D WITH_AOM_ENCODER=OFF \
		-D WITH_AOM_DECODER=OFF \
		-D WITH_X265=OFF \
		-D WITH_X264=OFF \
		-D WITH_OpenH264_DECODER=OFF \
		-D WITH_SvtEnc=OFF \
		-D WITH_RAV1E=OFF \
		-D WITH_DAV1D=OFF \
		-D WITH_LIBDE265=OFF \
		-D WITH_FFMPEG_DECODER=ON \
		-D FFMPEG_ROOT="$USED_PREFIX" \
		-D WITH_LIBSHARPYUV=OFF \
		-D CMAKE_DISABLE_FIND_PACKAGE_TIFF=TRUE \
		-D CMAKE_DISABLE_FIND_PACKAGE_JPEG=TRUE \
		-D CMAKE_DISABLE_FIND_PACKAGE_PNG=TRUE \
		-D WITH_EXAMPLES=OFF
}

stage_outputs() {
	case "$1" in
		dav1d | openh264 | libvpx | libavif | libheif) echo "local/lib/lib${1#lib}.a" ;;
		libjxl)
			local name
			for name in jxl jxl_cms jxl_threads hwy brotlidec brotlienc brotlicommon; do
				echo "local/lib/lib$name.a"
			done ;;
		regex) echo regex/include/boost/regex.hpp ;;
		ffmpeg)
			local name
			for name in avfilter avformat avcodec swresample swscale avutil; do
				echo "local/lib/lib$name.a"
			done ;;
	esac
}

check_outputs() {
	local file path platforms expected
	case "$TELE_SDK" in
		iphoneos) expected=2 ;;
		iphonesimulator) expected=7 ;;
	esac
	for file in $(stage_outputs "$1"); do
		path="$TELE_IOS_LIBS/$TELE_SDK/$file"
		[[ "$file" == *.a ]] || continue
		if [ "$(lipo -archs "$path")" != arm64 ]; then
			echo "$path: not arm64 only" >&2
			return 1
		fi
		platforms="$(otool -l "$path" | awk '$1 == "platform" { print $2 }' | sort -u)"
		if [ "$platforms" != "$expected" ]; then
			echo "$path: platforms '$platforms', expected $expected" >&2
			return 1
		fi
	done
}

outputs_exist() {
	local file
	for file in $(stage_outputs "$1"); do
		[ -f "$TELE_IOS_LIBS/$TELE_SDK/$file" ] || return 1
	done
}

run_stage() {
	local name="$1" marker="$TELE_IOS_LIBS/$TELE_SDK/.stages/$1" key log
	key="$({
		source_key "$name"
		declare -f "build_$name" meson_build cmake_build
		[ "$name" != ffmpeg ] || ffmpeg_options
		echo "$TELE_TRIPLE $(basename "$(realpath "$SDKROOT")")"
	} | hash_key)"
	if outputs_exist "$name" && [ "$(cat "$marker" 2>/dev/null)" = "$key" ]; then
		echo "[$TELE_SDK/$name] up to date"
		return
	fi
	if [ "$name" = ffmpeg ] && [ ! -f "$USED_PREFIX/lib/libopus.a" ]; then
		echo "[$TELE_SDK/ffmpeg] needs opus, run prepare_core.sh first" >&2
		return 1
	fi
	rm -f "$marker"
	mkdir -p "$(dirname "$marker")"
	build="$TELE_IOS_ROOT/build/deps/$TELE_SDK/$name"
	log="$TELE_IOS_LOGS/media-$TELE_SDK-$name.log"
	echo "[$TELE_SDK/$name] building, log: $log"
	ensure_source "$name" > "$log" 2>&1
	"build_$name" >> "$log" 2>&1
	check_outputs "$name"
	echo "$key" > "$marker"
	echo "[$TELE_SDK/$name] done"
}

for stage in "${stages[@]}"; do
	for sdk in "$@"; do
		case "$sdk" in
			iphoneos | iphonesimulator) ;;
			*) echo "bad target $sdk" >&2; exit 1 ;;
		esac
		tele_ios_target "$sdk"
		export PKG_CONFIG_LIBDIR="$USED_PREFIX/lib/pkgconfig"
		run_stage "$stage"
	done
done
