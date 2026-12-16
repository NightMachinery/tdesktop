#!/usr/bin/env bash
# Builds the local dependencies for the packaged macOS build in docs/mac/build.md.
#
# Mirrors the steps in .github/workflows/mac_packaged.yml. The install prefix
# must NOT be a directory named "Libraries" next to the repository, or
# cmake/validate_special_target.cmake switches DESKTOP_APP_USE_PACKAGED off.
set -e

RepoPath="$(cd "$(dirname "$0")/.." && pwd)"
LibrariesPath="${LibrariesPath:-$(dirname "$RepoPath")/tdesktop-libs}"
TDE2E="${TDE2E:-51743dfd01dff6179e2d8f7095729caa4e2222e9}"
# Match the WebRTC commit pinned by prepare.py and mac_packaged.yml.
TgOwtM159=a9aea5d1b0bb02a9646941906d671186e9b8bace
TgOwt="${TgOwt:-$TgOwtM159}"
GIT="${GIT:-https://github.com}"

export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-13}"
export CMAKE_PREFIX_PATH="/opt/homebrew/opt/ffmpeg@6:/opt/homebrew/opt/openal-soft:/opt/homebrew/opt/openssl@3${CMAKE_PREFIX_PATH:+:$CMAKE_PREFIX_PATH}"

mkdir -p "$LibrariesPath"
cd "$LibrariesPath"
echo "Building into $LibrariesPath/local (deployment target $MACOSX_DEPLOYMENT_TARGET)"

OpusPrefix="$LibrariesPath/local/opus"
if [ ! -f "$OpusPrefix/lib/cmake/Opus/OpusConfig.cmake" ]; then
    echo "=== Opus 1.6.1 with DRED ==="
    OpusArchive=opus-1.6.1.tar.gz
    OpusHash=6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1
    CachedOpus="$(brew --cache -s opus)"
    if [[ "$CachedOpus" == *"--$OpusArchive" ]]; then
        [ -f "$CachedOpus" ] || brew fetch -s opus
        OpusArchive="$CachedOpus"
    else
        curl -fL -o "$OpusArchive" "https://downloads.xiph.org/releases/opus/$OpusArchive"
    fi
    echo "$OpusHash  $OpusArchive" | shasum -a 256 -c -
    tar -xzf "$OpusArchive"
    CFLAGS="-Werror=unguarded-availability-new -DUSE_WEIGHTS_FILE" \
        CPPFLAGS="-Werror=unguarded-availability-new" \
        cmake -S opus-1.6.1 -B opus-1.6.1/build -G Ninja \
            -DCMAKE_OSX_ARCHITECTURES="x86_64;arm64" \
            -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$OpusPrefix" \
            -DBUILD_SHARED_LIBS=OFF -DOPUS_DRED=ON
    cmake --build opus-1.6.1/build
    cmake --install opus-1.6.1/build
fi
export CMAKE_PREFIX_PATH="$OpusPrefix:$CMAKE_PREFIX_PATH"
export PKG_CONFIG_PATH="$OpusPrefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"

if [ ! -d "$LibrariesPath/local/rnnoise" ]; then
    echo "=== rnnoise ==="
    rm -rf rnnoise
    git clone --depth=1 $GIT/xiph/rnnoise.git
    cd rnnoise
    ./autogen.sh
    ./configure --prefix=$LibrariesPath/local/rnnoise --disable-examples --disable-doc
    make -j$(sysctl -n hw.logicalcpu)
    make install
    cd "$LibrariesPath"
fi

if [ -d "$LibrariesPath/local/tg_owt" ] \
        && [ "$(cat "$LibrariesPath/local/tg_owt/purple-commit" 2>/dev/null)" != "$TgOwt" ]; then
    echo "local/tg_owt is not tg_owt $TgOwt. Use a separate LibrariesPath to keep the current build working." >&2
    exit 1
fi
if [ ! -d "$LibrariesPath/local/tg_owt" ]; then
    echo "=== tg_owt $TgOwt ==="
    rm -rf tg_owt
    git init tg_owt
    cd tg_owt
    git remote add origin $GIT/desktop-app/tg_owt.git
    git fetch --depth=1 origin $TgOwt
    git reset --hard FETCH_HEAD
    git submodule update --init --recursive --depth=1
    if [ "$TgOwt" = "$TgOwtM159" ]; then
        git apply "$RepoPath/purple/patches/tg_owt/m159-clang15.patch"
    fi
    cmake -Bbuild . -G Ninja -DCMAKE_INSTALL_PREFIX=$LibrariesPath/local/tg_owt
    cmake --build build
    cmake --install build
    echo "$TgOwt" > "$LibrariesPath/local/tg_owt/purple-commit"
    cd "$LibrariesPath"
fi

if [ ! -d "$LibrariesPath/local/tde2e" ]; then
    echo "=== tde2e ==="
    rm -rf tde2e
    git init tde2e
    cd tde2e
    git remote add origin $GIT/tdlib/td.git
    git fetch --depth=1 origin $TDE2E
    git reset --hard FETCH_HEAD
    cmake -Bbuild . -G Ninja -DCMAKE_INSTALL_PREFIX=$LibrariesPath/local/tde2e -DTD_E2E_ONLY=ON
    cmake --build build
    cmake --install build
    cd "$LibrariesPath"
fi

echo "=== done ==="
du -sh "$LibrariesPath"/local/* 2>/dev/null || true
df -h / | tail -1
