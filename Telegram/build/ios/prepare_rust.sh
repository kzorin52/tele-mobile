#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
source "$root/Telegram/build/ios/env.sh"
patches="$root/Telegram/ThirdParty/patches"
recipe="$root/Telegram/build/prepare/prepare.py"
umbrella="$TELE_IOS_SRC/tdesktop_rust"

if [ $# -eq 0 ]; then
	set -- iphoneos iphonesimulator
fi

pin() {
	local value
	value="$(sed -n "s/^$1 = '\([^']*\)'\$/\1/p" "$recipe")"
	if [ -z "$value" ]; then
		echo "no $1 in $recipe" >&2
		return 1
	fi
	echo "$value"
}

toolchain="$(pin rustToolchain)"
tlottie="$(pin tlottieRevision)"
wallet="$(pin walletEngineRevision)"
tinyasr="$(pin tinyasrRevision)"
tinylid="$(pin tinylidRevision)"
tmath="$(pin tmathRevision)"
tmarkdown="$(pin tmarkdownRevision)"
tde2e=51743dfd01dff6179e2d8f7095729caa4e2222e9
wallet_tag="$(sed -n 's|.*gettele/money.git tele/""" + walletEngineRevision + """\(/[0-9]*\)$|\1|p' "$recipe")"
if [ -z "$wallet_tag" ]; then
	echo "no wallet-engine tag in $recipe" >&2
	exit 1
fi
wallet_tag="refs/tags/tele/$wallet$wallet_tag"

export RUSTUP_TOOLCHAIN="$toolchain"
export IPHONEOS_DEPLOYMENT_TARGET="$TELE_IOS_MIN"

hash_key() {
	shasum -a 256 | cut -d' ' -f1
}

is_ready() {
	[ "$(cat "$1" 2>/dev/null)" = "$2" ]
}

ensure_toolchain() {
	local targets=(aarch64-apple-ios aarch64-apple-ios-sim aarch64-apple-darwin) target
	if [ ! -x "$CARGO_HOME/bin/rustup" ]; then
		mkdir -p "$TELE_IOS_SRC"
		curl -fsSL --retry 3 -o "$TELE_IOS_SRC/rustup-init.sh" https://sh.rustup.rs
		sh "$TELE_IOS_SRC/rustup-init.sh" -y --no-modify-path --profile minimal --default-toolchain "$toolchain"
		rm "$TELE_IOS_SRC/rustup-init.sh"
	fi
	for target in "${targets[@]}"; do
		if [ ! -d "$RUSTUP_HOME/toolchains/$toolchain-aarch64-apple-darwin/lib/rustlib/$target/lib" ]; then
			rustup toolchain install "$toolchain" --profile minimal --no-self-update \
				--target "$(IFS=,; echo "${targets[*]}")"
			break
		fi
	done
}

ensure_source() {
	local name="$1" url="$2" ref="$3" patch="${4:-}"
	local dir="$TELE_IOS_SRC/$name" marker="$TELE_IOS_SRC/.ready-$name" key
	key="$({ echo "$url $ref"; [ -z "$patch" ] || cat "$patch"; } | hash_key)"
	if [ -d "$dir" ] && is_ready "$marker" "$key"; then
		return
	fi
	rm -rf "$marker" "$dir"
	git init -q "$dir"
	git -C "$dir" remote add origin "$url"
	git -C "$dir" config filter.lfs.process ""
	git -C "$dir" config filter.lfs.smudge ""
	git -C "$dir" config filter.lfs.required false
	if [ "$name" = tinyasr ]; then
		git -C "$dir" sparse-checkout set --cone include src
		git -C "$dir" fetch --depth=1 --filter=blob:none origin "$ref"
	else
		git -C "$dir" fetch --depth=1 origin "$ref"
	fi
	git -C "$dir" checkout -q FETCH_HEAD
	if [ -n "$patch" ]; then
		git -C "$dir" apply "$patch"
	fi
	echo "$key" > "$marker"
}

ensure_rust_sources() {
	ensure_source tlottie https://github.com/dkaraush/tlottie.git "$tlottie"
	ensure_source wallet-engine https://github.com/gettele/money.git "$wallet_tag" "$patches/wallet-engine.patch"
	ensure_source tinyasr https://github.com/dkaraush/tinyasr.git "$tinyasr"
	ensure_source tinylid https://github.com/dkaraush/tinylid.git "$tinylid"
	ensure_source tmath https://github.com/desktop-app/tmath.git "$tmath"
	ensure_source tmarkdown https://github.com/desktop-app/tmarkdown.git "$tmarkdown"
}

build_umbrella_target() {
	cargo rustc --locked --lib --release \
		--crate-type staticlib --crate-type cdylib \
		--target "$1" --target-dir "target/$1" \
		--config "profile.release.opt-level='z'" \
		--config "profile.release.lto='thin'" \
		--config "profile.release.codegen-units=1" \
		--config "profile.release.panic='unwind'" \
		--config "profile.release.package.tlottie.opt-level=3" \
		--config "profile.release.package.tinyasr.opt-level=3" \
		--config "profile.release.package.tinylid.opt-level=3" \
		--config "profile.release.package.tmath.opt-level=3" \
		--config "profile.release.package.tmarkdown.opt-level=3" \
		--config "profile.release.build-override.strip=false" \
		-- --print native-static-libs
}

build_umbrella() {
	local sdk job jobs=()
	mkdir -p "$umbrella/src"
	printf 'pub use ::%s;\n' tlottie wallet_engine tinyasr tinylid tmath_c tmarkdown_c > "$umbrella/src/lib.rs"
	cp "$patches/tdesktop_rust/Cargo.toml" "$patches/tdesktop_rust/Cargo.lock" "$umbrella/"
	(
		cd "$umbrella"
		cargo fetch --locked
		for sdk in "$@"; do
			tele_ios_target "$sdk"
			unset SDKROOT
			build_umbrella_target "$RUST_TARGET" &
			jobs+=($!)
		done
		for job in "${jobs[@]}"; do
			wait "$job"
		done
		rm -rf bindings
		cargo run --manifest-path "$TELE_IOS_SRC/wallet-engine/bindgen/cpp/bindgen/Cargo.toml" --locked -- \
			--library --out-dir bindings \
			"target/$RUST_TARGET/$RUST_TARGET/release/libtdesktop_rust.dylib"
	)
}

install_umbrella() {
	local include name
	tele_ios_target "$1"
	include="$USED_PREFIX/include"
	mkdir -p "$include"/{tlottie,tinyasr,tinylid,tmath,tmarkdown,wallet_engine} "$USED_PREFIX/src/wallet_engine"
	cp "$umbrella/target/$RUST_TARGET/$RUST_TARGET/release/libtdesktop_rust.a" "$USED_PREFIX/lib/"
	for name in tlottie tinyasr tinylid tmath tmarkdown; do
		rsync -rc "$TELE_IOS_SRC/$name/include/$name.h" "$include/$name/"
	done
	rsync -rc "$TELE_IOS_SRC/tmath/replay/" "$include/tmath/"
	rsync -rc --exclude=wallet_engine.cpp "$umbrella/bindings/" "$include/wallet_engine/"
	rsync -rc "$umbrella/bindings/wallet_engine.cpp" "$USED_PREFIX/src/wallet_engine/"
}

prepare_umbrella() {
	local key sdk pending=()
	key="$({
		echo "$toolchain $TELE_IOS_MIN $tlottie $wallet_tag $tinyasr $tinylid $tmath $tmarkdown"
		cat "$patches/wallet-engine.patch" "$patches"/tdesktop_rust/Cargo.{toml,lock}
		declare -f build_umbrella_target build_umbrella install_umbrella
	} | hash_key)"
	for sdk in "$@"; do
		if [ ! -f "$TELE_IOS_LIBS/$sdk/local/lib/libtdesktop_rust.a" ] \
			|| ! is_ready "$TELE_IOS_LIBS/$sdk/.ready-tdesktop_rust" "$key"; then
			pending+=("$sdk")
		fi
	done
	if [ ${#pending[@]} -eq 0 ]; then
		echo "tdesktop_rust: ready"
		return
	fi
	ensure_toolchain
	ensure_rust_sources
	build_umbrella "${pending[@]}"
	for sdk in "${pending[@]}"; do
		install_umbrella "$sdk"
		echo "$key" > "$TELE_IOS_LIBS/$sdk/.ready-tdesktop_rust"
	done
}

generate_tde2e() {
	local build="$TELE_IOS_ROOT/build/deps/host/tde2e" marker="$TELE_IOS_SRC/.ready-tde2e-generated"
	if is_ready "$marker" "$tde2e" \
		&& [ -f "$TELE_IOS_SRC/tde2e/td/generate/auto/td/telegram/e2e_api.cpp" ]; then
		return
	fi
	(
		tele_ios_target host
		rm -rf "$build"
		cmake -S "$TELE_IOS_SRC/tde2e" -B "$build" \
			-D CMAKE_BUILD_TYPE=Release \
			-D CMAKE_OSX_SYSROOT="$SDKROOT" \
			-D CMAKE_OSX_ARCHITECTURES=arm64 \
			-D CMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
			-D CCACHE_FOUND=0 \
			-D TD_GENERATE_SOURCE_FILES=ON
		cmake --build "$build" --target tl_generate_common tdmime_auto
	)
	echo "$tde2e" > "$marker"
}

build_tde2e() {
	local dir="$TELE_IOS_LIBS/$TELE_SDK/tde2e" openssl="$TELE_IOS_LIBS/$TELE_SDK/openssl3"
	local platform=(-D CMAKE_OSX_DEPLOYMENT_TARGET=15.0)
	if [ "$TELE_SDK" != host ]; then
		platform=(
			-D CMAKE_SYSTEM_NAME=iOS
			-D CMAKE_SYSTEM_PROCESSOR=arm64
			-D CMAKE_OSX_DEPLOYMENT_TARGET="$TELE_IOS_MIN"
			-D CMAKE_MACOSX_BUNDLE=OFF
		)
	fi
	rm -rf "$dir"
	mkdir -p "$dir/out"
	ln -s "$TELE_IOS_SRC/tde2e/tde2e" "$dir/tde2e"
	cmake -S "$TELE_IOS_SRC/tde2e" -B "$dir/out/Release" \
		"${platform[@]}" \
		-D CMAKE_BUILD_TYPE=Release \
		-D CMAKE_OSX_SYSROOT="$SDKROOT" \
		-D CMAKE_OSX_ARCHITECTURES=arm64 \
		-D CCACHE_FOUND=0 \
		-D OPENSSL_FOUND=1 \
		-D OPENSSL_INCLUDE_DIR="$openssl/include" \
		-D OPENSSL_SSL_LIBRARY="$openssl/libssl.a" \
		-D OPENSSL_CRYPTO_LIBRARY="$openssl/libcrypto.a" \
		-D ZLIB_FOUND=1 \
		-D ZLIB_INCLUDE_DIR="$USED_PREFIX/include" \
		-D ZLIB_LIBRARIES="$USED_PREFIX/lib/libz.a" \
		-D TDUTILS_USE_EXTERNAL_DEPENDENCIES=OFF \
		-D TD_E2E_ONLY=ON
	cmake --build "$dir/out/Release" --target tde2e tdutils
}

prepare_tde2e() {
	local sdk key marker file
	for sdk in "$@"; do
		tele_ios_target "$sdk"
		marker="$TELE_IOS_LIBS/$sdk/.ready-tde2e"
		key="$({ echo "$tde2e $TELE_IOS_MIN"; declare -f generate_tde2e build_tde2e; } | hash_key)"
		if [ -f "$TELE_IOS_LIBS/$sdk/tde2e/out/Release/tde2e/libtde2e.a" ] && is_ready "$marker" "$key"; then
			echo "tde2e $sdk: ready"
			continue
		fi
		for file in openssl3/libcrypto.a openssl3/include/openssl/opensslv.h local/lib/libz.a local/include/zlib.h; do
			if [ ! -f "$TELE_IOS_LIBS/$sdk/$file" ]; then
				echo "tde2e $sdk: run prepare_core.sh first, $TELE_IOS_LIBS/$sdk/$file is missing" >&2
				return 1
			fi
		done
		rm -f "$marker"
		ensure_source tde2e https://github.com/tdlib/td.git "$tde2e"
		generate_tde2e
		tele_ios_target "$sdk"
		build_tde2e
		echo "$key" > "$marker"
	done
}

prepare_umbrella "$@"
prepare_tde2e "$@"
