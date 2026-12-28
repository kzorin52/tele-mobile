#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
source "$root/Telegram/build/ios/env.sh"
patches="$root/Telegram/ThirdParty/patches"

device_stages=(zlib mozjpeg openssl3 opus xz rnnoise openal-soft)
host_stages=(zlib mozjpeg openssl3)

if [ $# -eq 0 ]; then
	set -- host iphoneos iphonesimulator
fi

hash_key() {
	shasum -a 256 | cut -d' ' -f1
}

revision() {
	case "$1" in
		zlib) echo e3dc0a85b7032e98380dec011bc8f2c2ee0d8fca ;;
		mozjpeg) echo v4.1.5 ;;
		openssl3) echo openssl-3.5.10 ;;
		opus) echo 6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1 ;;
		xz) echo 05af863c3166cddeb4ab935829b14e995c8346b4 ;;
		rnnoise) echo d8ea2b0 ;;
		openal-soft) echo 650b967eb5 ;;
	esac
}

repository() {
	case "$1" in
		zlib) echo https://github.com/madler/zlib.git ;;
		mozjpeg) echo https://github.com/mozilla/mozjpeg.git ;;
		openssl3) echo https://github.com/openssl/openssl ;;
		xz) echo https://github.com/tukaani-project/xz.git ;;
		rnnoise) echo https://github.com/desktop-app/rnnoise.git ;;
		openal-soft) echo https://github.com/telegramdesktop/openal-soft.git ;;
	esac
}

patch_files() {
	case "$1" in
		zlib) ls "$patches"/minizip/*.patch ;;
		opus) ls "$patches"/opus/*.patch ;;
		xz) echo "$patches/xz-5.4.patch" ;;
	esac
}

source_key() {
	{
		revision "$1"
		patch_files "$1" | while read -r file; do cat "$file"; done
		declare -f fetch_source
	} | hash_key
}

fetch_source() {
	local name="$1" dir="$TELE_IOS_SRC/$1" rev file
	rev="$(revision "$name")"
	mkdir -p "$TELE_IOS_SRC"
	if [ "$name" = opus ]; then
		rm -rf "$dir"
		mkdir -p "$dir"
		curl -fL --retry 3 -o "$dir.tar.gz" https://downloads.xiph.org/releases/opus/opus-1.6.1.tar.gz
		echo "$rev  $dir.tar.gz" | shasum -a 256 -c -
		tar -xzf "$dir.tar.gz" -C "$dir" --strip-components=1
		rm "$dir.tar.gz"
	elif [ "$name" = openssl3 ]; then
		rm -rf "$dir"
		git clone --depth 1 -b "$rev" "$(repository "$name")" "$dir"
	else
		[ -d "$dir/.git" ] || git clone "$(repository "$name")" "$dir"
		git -C "$dir" checkout -f "$rev"
		git -C "$dir" clean -fdx
	fi
	patch_files "$name" | while read -r file; do
		(cd "$dir" && GIT_CEILING_DIRECTORIES="$TELE_IOS_SRC" git apply "$file")
	done
	if [ "$name" = xz ]; then
		sed -i '' '\@check_symbol_exists(futimens "sys/types.h;sys/stat.h" HAVE_FUTIMENS)@d' "$dir/CMakeLists.txt"
	fi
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

cmake_configure() {
	local name="$1" flags="${2:-} -Werror=unguarded-availability-new"
	shift 2
	local platform=(-D CMAKE_OSX_DEPLOYMENT_TARGET=15.0)
	if [ "$TELE_SDK" != host ]; then
		platform=(
			-D CMAKE_SYSTEM_NAME=iOS
			-D CMAKE_SYSTEM_PROCESSOR=arm64
			-D CMAKE_OSX_DEPLOYMENT_TARGET="$TELE_IOS_MIN"
			-D CMAKE_MACOSX_BUNDLE=OFF
		)
	fi
	build="$TELE_IOS_ROOT/build/deps/$TELE_SDK/$name"
	rm -rf "$build"
	cmake -S "$TELE_IOS_SRC/$name" -B "$build" \
		"${platform[@]}" \
		-D CMAKE_OSX_SYSROOT="$SDKROOT" \
		-D CMAKE_OSX_ARCHITECTURES=arm64 \
		-D CMAKE_FIND_ROOT_PATH="$USED_PREFIX" \
		-D CMAKE_INSTALL_PREFIX="$USED_PREFIX" \
		-D CMAKE_C_FLAGS="$flags" \
		-D CMAKE_CXX_FLAGS="$flags" \
		"$@"
}

build_zlib() {
	cmake_configure zlib "" \
		-D CMAKE_BUILD_TYPE=Release \
		-D ZLIB_BUILD_SHARED=OFF \
		-D ZLIB_BUILD_TESTING=OFF \
		-D ZLIB_BUILD_MINIZIP=ON \
		-D ZLIB_MINIZIP_BUILD_SHARED=OFF \
		-D ZLIB_MINIZIP_BUILD_TESTING=OFF
	cmake --build "$build"
	cmake --install "$build"
	mkdir -p "$USED_PREFIX/include/minizip"
	mv "$USED_PREFIX"/include/{crypt,ints,ioapi,mztools,unzip,zip}.h "$USED_PREFIX/include/minizip/"
}

build_mozjpeg() {
	cmake_configure mozjpeg "" \
		-D CMAKE_POLICY_VERSION_MINIMUM=3.5 \
		-D CMAKE_BUILD_TYPE=Release \
		-D WITH_JPEG8=ON \
		-D ENABLE_SHARED=OFF \
		-D REQUIRE_SIMD=ON \
		-D PNG_SUPPORTED=OFF
	cmake --build "$build"
	cmake --install "$build"
}

build_openssl3() {
	local dir="$TELE_IOS_LIBS/$TELE_SDK/openssl3" target minimum
	case "$TELE_SDK" in
		iphoneos)
			target=ios64-xcrun
			minimum="-mios-version-min=$TELE_IOS_MIN" ;;
		iphonesimulator)
			target=iossimulator-arm64-xcrun
			minimum="-mios-simulator-version-min=$TELE_IOS_MIN" ;;
		host)
			target=darwin64-arm64-cc
			minimum=-mmacosx-version-min=15.0 ;;
	esac
	mkdir -p "$dir"
	rsync -a --delete --exclude=.git "$TELE_IOS_SRC/openssl3/" "$dir/"
	(
		cd "$dir"
		CC="ccache clang" ./Configure --prefix="$USED_PREFIX" no-shared no-tests "$target" "$minimum"
		make build_libs -j"$JOBS"
	)
}

build_opus() {
	cmake_configure opus -DUSE_WEIGHTS_FILE \
		-D CMAKE_BUILD_TYPE=Release \
		-D OPUS_DRED=ON
	cmake --build "$build"
	cmake --install "$build"
}

build_xz() {
	cmake_configure xz "" \
		-D CMAKE_BUILD_TYPE=Release \
		-D BUILD_SHARED_LIBS=OFF
	cmake --build "$build" --target liblzma
	cmake --install "$build" --component liblzma_Development
}

build_rnnoise() {
	local dir="$TELE_IOS_LIBS/$TELE_SDK/rnnoise"
	cmake_configure rnnoise "" \
		-D CMAKE_BUILD_TYPE=Release
	cmake --build "$build"
	rm -rf "$dir"
	mkdir -p "$dir/out/Release"
	cp -R "$TELE_IOS_SRC/rnnoise/include" "$dir/include"
	cp "$build/librnnoise.a" "$dir/out/Release/"
}

build_openal-soft() {
	cmake_configure openal-soft "" \
		-D CMAKE_BUILD_TYPE=RelWithDebInfo \
		-D ALSOFT_EXAMPLES=OFF \
		-D ALSOFT_UTILS=OFF \
		-D ALSOFT_TESTS=OFF \
		-D ALSOFT_REQUIRE_COREAUDIO=ON \
		-D LIBTYPE:STRING=STATIC
	cmake --build "$build"
	cmake --install "$build"
}

stage_outputs() {
	case "$1" in
		zlib) echo "local/lib/libz.a local/lib/libminizip.a" ;;
		mozjpeg) echo "local/lib/libjpeg.a local/lib/libturbojpeg.a" ;;
		openssl3) echo "openssl3/libssl.a openssl3/libcrypto.a" ;;
		opus) echo "local/lib/libopus.a" ;;
		xz) echo "local/lib/liblzma.a" ;;
		rnnoise) echo "rnnoise/out/Release/librnnoise.a" ;;
		openal-soft) echo "local/lib/libopenal.a" ;;
	esac
}

check_outputs() {
	local file path platforms expected
	case "$TELE_SDK" in
		iphoneos) expected=2 ;;
		iphonesimulator) expected=7 ;;
		host) expected=1 ;;
	esac
	for file in $(stage_outputs "$1"); do
		path="$TELE_IOS_LIBS/$TELE_SDK/$file"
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
		declare -f "build_$name" cmake_configure
		echo "$TELE_TRIPLE $(basename "$(realpath "$SDKROOT")")"
	} | hash_key)"
	if outputs_exist "$name" && [ "$(cat "$marker" 2>/dev/null)" = "$key" ]; then
		echo "[$TELE_SDK/$name] up to date"
		return
	fi
	rm -f "$marker"
	mkdir -p "$(dirname "$marker")"
	log="$TELE_IOS_LOGS/core-$TELE_SDK-$name.log"
	echo "[$TELE_SDK/$name] building, log: $log"
	ensure_source "$name" > "$log" 2>&1
	"build_$name" >> "$log" 2>&1
	check_outputs "$name"
	echo "$key" > "$marker"
	echo "[$TELE_SDK/$name] done"
}

for stage in "${device_stages[@]}"; do
	for sdk in "$@"; do
		if [ "$sdk" = host ] && [[ " ${host_stages[*]} " != *" $stage "* ]]; then
			continue
		fi
		tele_ios_target "$sdk"
		run_stage "$stage"
	done
done
