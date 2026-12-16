#!/usr/bin/env bash
# Builds the Rust umbrella archive and headers for the packaged macOS build,
# following the pinned "Rust libraries" step in mac_packaged.yml. A shared
# archive avoids linking multiple copies of the Rust runtime.
#
# The workflow builds for the host only; this pins that to arm64, like the rest
# of the packaged build. The cdylib is built only because the C++ binding
# generator reads it; it is not installed, so find_library cannot pick it over
# the static archive.
#
#     purple/build_rust_deps.sh
#     RustWorkRoot=/Volumes/External/purple-deps/rust \
#         RustPrefix=/Volumes/External/purple-deps/tdesktop_rust \
#         purple/build_rust_deps.sh
#
# The toolchain, sources and cargo target live under RustWorkRoot, a few GB;
# the installed prefix is small. build_app.sh reads the same RustPrefix. The
# toolchain is the one the workflow pins, installed with its own RUSTUP_HOME and
# CARGO_HOME under RustWorkRoot, so ~/.rustup and ~/.cargo stay as they are.
# Re-running rebuilds the umbrella crate and reinstalls; clones are reused.
set -euo pipefail

RepoPath="$(cd "$(dirname "$0")/.." && pwd)"
LibrariesPath="${LibrariesPath:-$(dirname "$RepoPath")/tdesktop-libs}"

RustWorkRoot="${RustWorkRoot:-$LibrariesPath/rust-work}"
RustPrefix="${RustPrefix:-$LibrariesPath/local/tdesktop_rust}"

# Match the Rust libraries and patches pinned by the packaged workflow.
RustToolchain="${RustToolchain:-1.96.1}"
TlottieCommit="${TlottieCommit:-92df98dc209bc39b1e567ec74a8c86a0af5239de}"
WalletEngineCommit="${WalletEngineCommit:-e59e0d89d7ee90c388bf36e3334c5b276f396697}"
PatchesCommit="${PatchesCommit:-71afe87937d8e0a8d7b316fa458b632ad9d68578}"
TinyAsrCommit="${TinyAsrCommit:-e034289132667fa8e87dd8d474a4dc59d447b2dc}"
TinyLidCommit="${TinyLidCommit:-dc720ee2289ff0cbf5959a888294be1b928ac072}"
TmathCommit="${TmathCommit:-07d318749f99f6fb876d94191fb816595eb32eb3}"
TmarkdownCommit="${TmarkdownCommit:-dd7cf4866be733acc1e22becc257143f4720c198}"
Target=aarch64-apple-darwin

Workflow="$RepoPath/.github/workflows/mac_packaged.yml"
for pin in "$RustToolchain" "$TlottieCommit" "$WalletEngineCommit" "$PatchesCommit" \
    "$TinyAsrCommit" "$TinyLidCommit" "$TmathCommit" "$TmarkdownCommit"; do
    if ! command grep -q "\"$pin\"" "$Workflow"; then
        echo "mac_packaged.yml no longer pins $pin; update this script first." >&2
        exit 1
    fi
done

# The same target build_app.sh and build_deps.sh build for.
export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-13}"
export RUSTUP_HOME="$RustWorkRoot/rustup"
export CARGO_HOME="$RustWorkRoot/cargo"
export RUSTUP_TOOLCHAIN="$RustToolchain"
export CARGO_TARGET_DIR="$RustWorkRoot/target"
mkdir -p "$RustWorkRoot" "$RUSTUP_HOME" "$CARGO_HOME"

# ---------------------------------------------------------------- toolchain

# The rustup already on PATH manages a second home here. CARGO_HOME/bin is
# not populated by toolchain installs, so the proxies stay the ones on PATH,
# which honour RUSTUP_HOME and RUSTUP_TOOLCHAIN.
if ! command -v rustup >/dev/null; then
    echo "rustup is needed on PATH (https://rustup.rs)." >&2
    exit 1
fi
rustup toolchain install "$RustToolchain" --profile minimal --target "$Target"
echo "rustc: $(rustc --version)"

# ---------------------------------------------------------------- sources

# One commit each, fetched by id as the workflow does; LFS objects are skipped
# there too.
checkout() {
    local name="$1" url="$2" commit="$3"
    shift 3
    if [ ! -d "$RustWorkRoot/$name/.git" ]; then
        git init --quiet "$RustWorkRoot/$name"
        git -C "$RustWorkRoot/$name" remote add origin "$url"
        if [ "$name" = tinyasr ]; then
            git -C "$RustWorkRoot/$name" sparse-checkout set --cone include src
        fi
    fi
    if [ "$(git -C "$RustWorkRoot/$name" rev-parse --verify --quiet HEAD)" != "$commit" ]; then
        echo "=== fetching $name ==="
        GIT_LFS_SKIP_SMUDGE=1 git -C "$RustWorkRoot/$name" fetch --depth=1 "$@" origin "$commit"
    fi
    GIT_LFS_SKIP_SMUDGE=1 git -C "$RustWorkRoot/$name" reset --quiet --hard "$commit"
    echo "$name at $(git -C "$RustWorkRoot/$name" rev-parse HEAD)"
}

checkout rust-patches https://github.com/desktop-app/patches.git "$PatchesCommit"
checkout tlottie https://github.com/dkaraush/tlottie.git "$TlottieCommit"
checkout wallet-engine https://github.com/i582/wallet-engine.git "$WalletEngineCommit"
checkout tinyasr https://github.com/dkaraush/tinyasr.git "$TinyAsrCommit" --filter=blob:none
checkout tinylid https://github.com/dkaraush/tinylid.git "$TinyLidCommit"
checkout tmath https://github.com/desktop-app/tmath.git "$TmathCommit"
checkout tmarkdown https://github.com/desktop-app/tmarkdown.git "$TmarkdownCommit"

# The workflow applies this patch on a fresh clone; the hard reset above
# undoes an earlier run's copy first, so it always applies to clean sources.
git -C "$RustWorkRoot/wallet-engine" clean -fdq
git -C "$RustWorkRoot/wallet-engine" apply "$RustWorkRoot/rust-patches/wallet-engine.patch"

# ---------------------------------------------------------------- build

Umbrella="$RustWorkRoot/tdesktop_rust"
rm -rf "$Umbrella"
(cd "$RustWorkRoot" && cargo new --lib --vcs none tdesktop_rust)
printf '%s\n' 'pub use ::tlottie;' 'pub use ::wallet_engine;' \
    'pub use ::tinyasr;' 'pub use ::tinylid;' 'pub use ::tmath_c;' \
    'pub use ::tmarkdown_c;' > "$Umbrella/src/lib.rs"
# Keep wallet-engine's locked serde release, which Cargo cannot select anew.
cp "$RustWorkRoot/wallet-engine/Cargo.lock" "$Umbrella/"
(cd "$Umbrella" \
    && cargo add --path ../wallet-engine \
    && cargo add --path ../tlottie --features c-api \
    && cargo add --path ../tinyasr --features c-api \
    && cargo add --path ../tinylid --features c-api \
    && cargo add --path ../tmath/ffi \
    && cargo add --path ../tmarkdown/ffi)

(cd "$Umbrella" && nice -n 15 cargo rustc --lib --release \
    --crate-type staticlib --crate-type cdylib \
    --target "$Target" \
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
    -- --print native-static-libs)

Release="$CARGO_TARGET_DIR/$Target/release"

# ---------------------------------------------------------------- install

rm -rf "$RustPrefix"
mkdir -p "$RustPrefix/lib" "$RustPrefix/include/wallet_engine"
for name in tlottie tinyasr tinylid tmath tmarkdown; do
    mkdir -p "$RustPrefix/include/$name"
    cp "$RustWorkRoot/$name/include/$name.h" "$RustPrefix/include/$name/"
done
cp -R "$RustWorkRoot/tmath/replay/." "$RustPrefix/include/tmath/"
cp "$Release/libtdesktop_rust.a" "$RustPrefix/lib/"
(cd "$Umbrella" && cargo run \
    --manifest-path ../wallet-engine/bindgen/cpp/bindgen/Cargo.toml --locked -- \
    --library --out-dir "$RustPrefix/include/wallet_engine" \
    "$Release/libtdesktop_rust.dylib")

# Apple clang 15 (Xcode 15.1) lacks class template argument deduction for
# aggregates (P1816, clang 17), which the generated binding relies on for
# RustFutureHandleGuard. One explicit deduction guide names the same type.
python3 - "$RustPrefix/include/wallet_engine/wallet_engine.cpp" <<'PY'
import sys
path = sys.argv[1]
text = open(path).read()
guide = ('template <typename F>\n'
    'RustFutureHandleGuard(uint64_t, F) -> RustFutureHandleGuard<F>;\n')
anchor = '    ~RustFutureHandleGuard() {\n        free(handle);\n    }\n};\n'
if guide not in text:
    if text.count(anchor) != 1:
        sys.exit('wallet_engine.cpp: RustFutureHandleGuard changed; recheck the clang 15 guide')
    text = text.replace(anchor, anchor + guide)
    open(path, 'w').write(text)
PY

# The packaged route compiles wallet_engine.cpp from the header's directory,
# where the generator writes it.
for file in lib/libtdesktop_rust.a include/tlottie/tlottie.h \
        include/tinyasr/tinyasr.h include/tinylid/tinylid.h \
        include/tmath/tmath.h include/tmarkdown/tmarkdown.h \
        include/wallet_engine/wallet_engine.hpp \
        include/wallet_engine/wallet_engine.cpp; do
    if [ ! -f "$RustPrefix/$file" ]; then
        echo "missing $RustPrefix/$file" >&2
        exit 1
    fi
done
printf '%s %s\n' toolchain "$RustToolchain" tlottie "$TlottieCommit" \
    wallet-engine "$WalletEngineCommit" patches "$PatchesCommit" \
    tinyasr "$TinyAsrCommit" tinylid "$TinyLidCommit" tmath "$TmathCommit" \
    tmarkdown "$TmarkdownCommit" > "$RustPrefix/purple-pins.txt"
lipo -info "$RustPrefix/lib/libtdesktop_rust.a"
du -sh "$RustPrefix"
echo "=== installed into $RustPrefix ==="
