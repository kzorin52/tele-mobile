#!/usr/bin/env bash
set -euo pipefail

usage() {
	echo "usage: build.sh iphonesimulator|iphoneos [--configure] [--configure-only]" >&2
	exit 2
}

sdk="${1:-}"
case "$sdk" in
	iphonesimulator|iphoneos) shift ;;
	*) usage ;;
esac
configure=
build=1
for arg in "$@"; do
	case "$arg" in
		--configure) configure=1 ;;
		--configure-only) configure=1; build= ;;
		*) usage ;;
	esac
done

here="$(cd "$(dirname "$0")" && pwd)"
source "$here/env.sh"
tree="$(cd "$here/../../.." && pwd)"
out="$TELE_IOS_ROOT/out"
host_build="$TELE_IOS_ROOT/build/host"
host_tools="$tree/Telegram/build/mobile/host_tools"
app_build="$TELE_IOS_ROOT/build/$sdk"
host_qt="$TELE_IOS_LIBS/host/local/Qt-$QT"
if ! grep -qxF "CMAKE_HOME_DIRECTORY:INTERNAL=$host_tools" "$host_build/CMakeCache.txt" 2>/dev/null; then
	rm -rf "$host_build"
fi
mkdir -p "$out" "$host_build" "$app_build"

(
	tele_ios_target host
	if [[ -n "$configure" || ! -f "$host_build/build.ninja" ]]; then
		cmake -S "$host_tools" -B "$host_build" -G Ninja \
			-DCMAKE_BUILD_TYPE=Release \
			-DCMAKE_OSX_SYSROOT="$SDKROOT" \
			-DCMAKE_OSX_ARCHITECTURES=arm64 \
			-DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
			-DCMAKE_PREFIX_PATH="$host_qt;$USED_PREFIX" \
			-DCMAKE_IGNORE_PREFIX_PATH="/opt/homebrew;/usr/local"
	fi
	cmake --build "$host_build" --parallel "$JOBS"
)

tele_ios_target "$sdk"
if [[ "$(cat "$app_build/tele_cpu_flags" 2>/dev/null)" != "$TELE_CPU_FLAGS" ]]; then
	configure=1
fi
if [[ -n "$configure" || ! -f "$app_build/build.ninja" ]]; then
	(
		set +x
		set -a
		source "$TELE_IOS_ROOT/api.env"
		set +a
		: "${TDESKTOP_API_ID:?missing in api.env}" "${TDESKTOP_API_HASH:?missing in api.env}"
		cmake -S "$tree" -B "$app_build" -G Ninja \
			-DCMAKE_BUILD_TYPE=Release \
			-DCMAKE_SYSTEM_NAME=iOS \
			-DCMAKE_OSX_SYSROOT="$sdk" \
			-DCMAKE_OSX_ARCHITECTURES=arm64 \
			-DCMAKE_OSX_DEPLOYMENT_TARGET="$TELE_IOS_MIN" \
			-DCMAKE_C_FLAGS="$TELE_CPU_FLAGS" \
			-DCMAKE_CXX_FLAGS="$TELE_CPU_FLAGS" \
			-DCMAKE_OBJC_FLAGS="$TELE_CPU_FLAGS" \
			-DCMAKE_OBJCXX_FLAGS="$TELE_CPU_FLAGS" \
			-DCMAKE_IGNORE_PREFIX_PATH="/opt/homebrew;/usr/local" \
			-DPython3_EXECUTABLE="$(command -v python3)" \
			-DDESKTOP_APP_IOS_LIBS="$TELE_IOS_LIBS/$sdk" \
			-DDESKTOP_APP_HOST_TOOLS="$host_build/bin" \
			-DQT_HOST_PATH="$host_qt" \
			-DDESKTOP_APP_DISABLE_AUTOUPDATE=ON \
			-DDESKTOP_APP_DISABLE_CRASH_REPORTS=ON \
			-DTELE_IOS_BUNDLE_ID="${TELE_IOS_BUNDLE_ID:-dev.tele.ios}" \
			-DTELE_IOS_HEAVY_JOBS="${TELE_IOS_HEAVY_JOBS:-10}" \
			-DTDESKTOP_API_ID="$TDESKTOP_API_ID" \
			-DTDESKTOP_API_HASH="$TDESKTOP_API_HASH"
	)
	echo "$TELE_CPU_FLAGS" > "$app_build/tele_cpu_flags"
fi
[[ -n "$build" ]] || exit 0

cmake --build "$app_build" --target Telegram --parallel "$JOBS" -- -k 0
app="$app_build/tele.app"
plutil -lint "$app/Info.plist"

if [[ "$sdk" == iphoneos ]]; then
	stage="$(mktemp -d "$out/ipa.XXXXXX")"
	trap 'rm -rf "$stage"' EXIT
	mkdir "$stage/Payload"
	ditto "$app" "$stage/Payload/tele.app"
	rm -rf "$stage/Payload/tele.app/_CodeSignature" "$stage/Payload/tele.app/embedded.mobileprovision"
	xcrun strip -S -x "$stage/Payload/tele.app/tele"
	if codesign -d "$stage/Payload/tele.app/tele" 2>/dev/null; then
		codesign --remove-signature "$stage/Payload/tele.app/tele"
	fi
	rm -f "$stage/tele.ipa"
	(cd "$stage" && zip -qry tele.ipa Payload)
	mv -f "$stage/tele.ipa" "$out/tele.ipa"
	cp "$tree/Telegram/Telegram-iOS.entitlements" "$out/tele.entitlements"
	echo "$out/tele.ipa"
else
	echo "$app"
fi
