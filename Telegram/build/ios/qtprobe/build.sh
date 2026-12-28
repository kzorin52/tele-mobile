#!/usr/bin/env bash
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
source "$here/../env.sh"

device_name=tele-ios-probe
bundle=org.tele.qtprobe
out="$TELE_IOS_ROOT/out"

configure() {
	tele_ios_target "$1"
	local extra=()
	if [ "$1" = host ]; then
		extra=(-D CMAKE_OSX_SYSROOT="$SDKROOT" -D CMAKE_OSX_DEPLOYMENT_TARGET=15.0)
	else
		local platform=iPhoneOS
		[ "$1" = iphoneos ] || platform=iPhoneSimulator
		extra=(-D CMAKE_OSX_SYSROOT="$1"
			-D CMAKE_FIND_ROOT_PATH="$USED_PREFIX"
			-D CMAKE_OSX_DEPLOYMENT_TARGET="$TELE_IOS_MIN"
			-D QT_HOST_PATH="$TELE_IOS_LIBS/host/local/Qt-$QT"
			-D PROBE_PLATFORM="$platform" -D PROBE_SDK="$1")
	fi
	cmake -S "$here" -B "$TELE_IOS_ROOT/build/qtprobe/$1" \
		-D CMAKE_TOOLCHAIN_FILE="$USED_PREFIX/Qt-$QT/lib/cmake/Qt6/qt.toolchain.cmake" \
		-D CMAKE_PREFIX_PATH="$USED_PREFIX" \
		-D CMAKE_IGNORE_PREFIX_PATH="/opt/homebrew;/usr/local" \
		-D CMAKE_MAKE_PROGRAM="$(command -v ninja)" \
		-D CMAKE_OSX_ARCHITECTURES=arm64 \
		-D CMAKE_BUILD_TYPE=Release \
		-D QT_NO_SET_DEFAULT_IOS_LAUNCH_SCREEN=ON \
		"${extra[@]}"
	cmake --build "$TELE_IOS_ROOT/build/qtprobe/$1"
}

package() {
	local stage="$TELE_IOS_ROOT/build/qtprobe/ipa"
	rm -rf "$stage"
	mkdir -p "$stage/Payload" "$out"
	cp -R "$TELE_IOS_ROOT/build/qtprobe/iphoneos/qtprobe.app" "$stage/Payload/"
	strip -S -x "$stage/Payload/qtprobe.app/qtprobe"
	plutil -convert binary1 "$stage/Payload/qtprobe.app/Info.plist"
	rm -f "$out/qtprobe.ipa"
	(cd "$stage" && zip -qry "$out/qtprobe.ipa" Payload)
}

simulator() {
	local id
	id="$(xcrun simctl list devices | sed -n "s/^ *$device_name (\([0-9A-F-]*\)).*/\1/p" | head -1)"
	if [ -z "$id" ]; then
		id="$(xcrun simctl create "$device_name" com.apple.CoreSimulator.SimDeviceType.iPhone-17-Pro-Max)"
	fi
	xcrun simctl bootstatus "$id" -b >&2
	echo "$id"
}

shots() {
	local id folder shot name mode show data
	id="$(simulator)"
	folder="$out/qtprobe"
	mkdir -p "$folder"
	xcrun simctl install "$id" "$TELE_IOS_ROOT/build/qtprobe/iphonesimulator/qtprobe.app"
	data="$(xcrun simctl get_app_container "$id" "$bundle" data)"
	for shot in "$@"; do
		mode="${shot%%-*}"
		show="${shot#*-}"
		xcrun simctl terminate "$id" "$bundle" 2>/dev/null || true
		rm -f "$data/Documents/probe.log" "$data/Documents/shot.png"
		xcrun simctl launch "$id" "$bundle" "--mode=$mode" "--show=$show"
		for _ in $(seq 40); do
			grep -qs '^done' "$data/Documents/probe.log" && break
			sleep 0.5
		done
		name="$folder/$shot"
		xcrun simctl io "$id" screenshot "$name.png" 2>/dev/null
		cp "$data/Documents/shot.png" "$name-inapp.png" || true
		cp "$data/Documents/probe.log" "$name.log" || echo "no log: $shot"
	done
}

case "$1" in
	host) configure host; "$TELE_IOS_ROOT/build/qtprobe/host/qtprobe" ;;
	iphoneos) configure iphoneos; package ;;
	iphonesimulator) configure iphonesimulator ;;
	shots) shift; shots "$@" ;;
esac
