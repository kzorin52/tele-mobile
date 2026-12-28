#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
source "$root/Telegram/build/ios/env.sh"
patches="$root/Telegram/build/ios/webrtc_patches"
revision=b0f60203a4348eb4062346a18276170a499f9234
source_dir="$TELE_IOS_SRC/tg_owt"

if [ $# -eq 0 ]; then
	set -- iphoneos iphonesimulator
fi

hash_key() {
	shasum -a 256 | cut -d' ' -f1
}

source_key() {
	{
		echo "$revision"
		cat "$patches"/*.patch
	} | hash_key
}

ensure_source() {
	local marker="$TELE_IOS_SRC/.ready-tg_owt" key
	key="$(source_key)"
	if [ -d "$source_dir" ] && [ "$(cat "$marker" 2>/dev/null)" = "$key" ]; then
		return
	fi
	rm -f "$marker"
	[ -d "$source_dir/.git" ] || git init -q "$source_dir"
	git -C "$source_dir" cat-file -e "$revision^{commit}" 2>/dev/null \
		|| git -C "$source_dir" fetch --depth 1 https://github.com/desktop-app/tg_owt.git "$revision"
	git -C "$source_dir" -c advice.detachedHead=false checkout -f "$revision"
	git -C "$source_dir" clean -fdx
	git -C "$source_dir" submodule update --init --recursive --force --depth 1
	git -C "$source_dir" apply "$patches"/*.patch
	echo "$key" > "$marker"
}

build_webrtc() {
	local build="$TELE_IOS_ROOT/build/deps/$TELE_SDK/tg_owt" out="$1"
	rm -rf "$build" "$out"
	cmake -S "$source_dir" -B "$build" \
		-D CMAKE_BUILD_TYPE=Release \
		-D CMAKE_SYSTEM_NAME=iOS \
		-D CMAKE_SYSTEM_PROCESSOR=arm64 \
		-D CMAKE_OSX_SYSROOT="$SDKROOT" \
		-D CMAKE_OSX_ARCHITECTURES=arm64 \
		-D CMAKE_OSX_DEPLOYMENT_TARGET="$TELE_IOS_MIN" \
		-D TG_OWT_SPECIAL_TARGET=ios \
		-D TG_OWT_LIBJPEG_INCLUDE_PATH="$USED_PREFIX/include" \
		-D TG_OWT_OPENSSL_INCLUDE_PATH="$TELE_IOS_LIBS/$TELE_SDK/openssl3/include" \
		-D TG_OWT_OPUS_INCLUDE_PATH="$USED_PREFIX/include/opus" \
		-D TG_OWT_LIBVPX_INCLUDE_PATH="$USED_PREFIX/include" \
		-D TG_OWT_OPENH264_INCLUDE_PATH="$USED_PREFIX/include" \
		-D TG_OWT_FFMPEG_INCLUDE_PATH="$USED_PREFIX/include" \
		-D TG_OWT_DAV1D_INCLUDE_PATH="$USED_PREFIX/include"
	cmake --build "$build"
	mkdir -p "$out/out/Release"
	cp "$build/libtg_owt.a" "$out/out/Release/"
	rsync -a --prune-empty-dirs --include='*/' --include='*.h' --include='*.inc' --exclude='*' "$source_dir/src" "$out/"
	rm -rf "$build"
}

check_output() {
	local expected=2 platforms
	[ "$TELE_SDK" = iphoneos ] || expected=7
	platforms="$(otool -l "$1" | awk '$1 == "platform" { print $2 }' | sort -u)"
	if [ "$(lipo -archs "$1")" != arm64 ] || [ "$platforms" != "$expected" ]; then
		echo "$1: not arm64 only or platforms '$platforms', expected $expected" >&2
		return 1
	fi
}

for sdk in "$@"; do
	case "$sdk" in
		iphoneos | iphonesimulator) ;;
		*) echo "bad target $sdk" >&2; exit 1 ;;
	esac
	tele_ios_target "$sdk"
	out="$TELE_IOS_LIBS/$sdk/tg_owt"
	marker="$TELE_IOS_LIBS/$sdk/.stages/tg_owt"
	key="$({
		source_key
		declare -f build_webrtc
		echo "$TELE_TRIPLE $(basename "$(realpath "$SDKROOT")")"
	} | hash_key)"
	if [ -f "$out/out/Release/libtg_owt.a" ] && [ "$(cat "$marker" 2>/dev/null)" = "$key" ]; then
		echo "[$sdk/tg_owt] up to date"
		continue
	fi
	for file in local/lib/lib{jpeg,opus,vpx,openh264,dav1d,avcodec}.a openssl3/libcrypto.a; do
		if [ ! -f "$TELE_IOS_LIBS/$sdk/$file" ]; then
			echo "[$sdk/tg_owt] needs $file, run prepare_core.sh and prepare_media.sh first" >&2
			exit 1
		fi
	done
	rm -f "$marker"
	mkdir -p "$(dirname "$marker")"
	log="$TELE_IOS_LOGS/webrtc-$sdk.log"
	echo "[$sdk/tg_owt] building, log: $log"
	ensure_source > "$log" 2>&1
	build_webrtc "$out" >> "$log" 2>&1
	check_output "$out/out/Release/libtg_owt.a"
	echo "$key" > "$marker"
	echo "[$sdk/tg_owt] done"
done
