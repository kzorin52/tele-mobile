export TELE_IOS_ROOT="${TELE_IOS_ROOT:-$HOME/tele-ios}"
export TELE_IOS_SRC="$TELE_IOS_ROOT/src"
export TELE_IOS_LIBS="$TELE_IOS_ROOT/libs"
export TELE_IOS_LOGS="$TELE_IOS_ROOT/logs"
export TELE_IOS_MIN=18.0
export QT=6.12.1
export JOBS="$(sysctl -n hw.ncpu)"
export CARGO_HOME="$TELE_IOS_ROOT/cargo"
export RUSTUP_HOME="$TELE_IOS_ROOT/rustup"
export PATH="/opt/homebrew/bin:$CARGO_HOME/bin:$PATH"
export CMAKE_GENERATOR=Ninja
export CMAKE_BUILD_PARALLEL_LEVEL="$JOBS"
export CMAKE_C_COMPILER_LAUNCHER=ccache
export CMAKE_CXX_COMPILER_LAUNCHER=ccache
export CMAKE_OBJC_COMPILER_LAUNCHER=ccache
export CMAKE_OBJCXX_COMPILER_LAUNCHER=ccache
export CCACHE_DIR="$TELE_IOS_ROOT/ccache"
export CCACHE_MAXSIZE=30G
export CCACHE_BASEDIR="$TELE_IOS_ROOT"
export CCACHE_NOHASHDIR=1
export CCACHE_SLOPPINESS=pch_defines,time_macros,include_file_mtime,include_file_ctime

# usage: tele_ios_target iphoneos|iphonesimulator|host
tele_ios_target() {
	export TELE_SDK="$1"
	export USED_PREFIX="$TELE_IOS_LIBS/$1/local"
	export TELE_CPU_FLAGS=
	case "$1" in
		iphoneos)
			export SDKROOT="$(xcrun --sdk iphoneos --show-sdk-path)"
			export TELE_TRIPLE="arm64-apple-ios$TELE_IOS_MIN"
			export TELE_CPU_FLAGS=-mcpu=apple-a12
			export RUST_TARGET=aarch64-apple-ios ;;
		iphonesimulator)
			export SDKROOT="$(xcrun --sdk iphonesimulator --show-sdk-path)"
			export TELE_TRIPLE="arm64-apple-ios$TELE_IOS_MIN-simulator"
			export RUST_TARGET=aarch64-apple-ios-sim ;;
		host)
			export SDKROOT="$(xcrun --sdk macosx --show-sdk-path)"
			export TELE_TRIPLE="arm64-apple-macos15.0"
			export RUST_TARGET=aarch64-apple-darwin ;;
		*) echo "bad target $1" >&2; return 1 ;;
	esac
	mkdir -p "$USED_PREFIX"/{lib,include} "$TELE_IOS_LOGS"
}
