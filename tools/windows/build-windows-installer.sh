#!/usr/bin/env bash
# Cross-builds the Windows release and NSIS installer from Linux using mingw-w64.
# Requires: mingw-w64 (x86_64-w64-mingw32-g++), cmake, curl, and either a system
# `makensis` (apt install nsis) or one reachable via $MAKENSIS/$NSISDIR.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
HERE="$PWD"
REPO_ROOT="$HERE/../.."
SDL2_VER=2.32.10
SDL2_TTF_VER=2.24.0
SDL2_MIXER_VER=2.8.2

mkdir -p mingw-sdl
cd mingw-sdl
[ -d "SDL2-${SDL2_VER}" ] || { curl -sL -o sdl2.tar.gz "https://github.com/libsdl-org/SDL/releases/download/release-${SDL2_VER}/SDL2-devel-${SDL2_VER}-mingw.tar.gz"; tar xzf sdl2.tar.gz; }
[ -d "SDL2_ttf-${SDL2_TTF_VER}" ] || { curl -sL -o sdl2_ttf.tar.gz "https://github.com/libsdl-org/SDL_ttf/releases/download/release-${SDL2_TTF_VER}/SDL2_ttf-devel-${SDL2_TTF_VER}-mingw.tar.gz"; tar xzf sdl2_ttf.tar.gz; }
[ -d "SDL2_mixer-${SDL2_MIXER_VER}" ] || { curl -sL -o sdl2_mixer.tar.gz "https://github.com/libsdl-org/SDL_mixer/releases/download/release-${SDL2_MIXER_VER}/SDL2_mixer-devel-${SDL2_MIXER_VER}-mingw.tar.gz"; tar xzf sdl2_mixer.tar.gz; }
cd "$HERE"

BUILD_DIR="$REPO_ROOT/build-win"
cmake -S "$REPO_ROOT" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$HERE/mingw-w64-toolchain.cmake"
cmake --build "$BUILD_DIR" -j"$(nproc)" --target huffy_chess

STAGE="$HERE/win-stage"
rm -rf "$STAGE"
mkdir -p "$STAGE/assets/pieces/cburnett" "$STAGE/assets/sounds"
cp "$BUILD_DIR/huffy-chess.exe" "$STAGE/"
cp mingw-sdl/SDL2-${SDL2_VER}/x86_64-w64-mingw32/bin/SDL2.dll "$STAGE/"
cp mingw-sdl/SDL2_ttf-${SDL2_TTF_VER}/x86_64-w64-mingw32/bin/SDL2_ttf.dll "$STAGE/"
cp mingw-sdl/SDL2_mixer-${SDL2_MIXER_VER}/x86_64-w64-mingw32/bin/SDL2_mixer.dll "$STAGE/"
cp "$REPO_ROOT/huffy.png" "$STAGE/"
cp "$REPO_ROOT/assets/branding/huffy-chess.ico" "$STAGE/"
cp "$REPO_ROOT"/assets/pieces/cburnett/*.svg "$STAGE/assets/pieces/cburnett/"
cp "$REPO_ROOT"/assets/sounds/*.mp3 "$STAGE/assets/sounds/"
cp "$HERE/huffy-chess.nsi" "$STAGE/"

MAKENSIS="${MAKENSIS:-makensis}"
cd "$STAGE"
"$MAKENSIS" huffy-chess.nsi
echo "Installer written to $STAGE/HuffyChess-0.1.3-win64-installer.exe"
