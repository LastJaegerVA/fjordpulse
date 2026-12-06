#!/usr/bin/env bash
# Builds Fjordpulse.
#   ./build.sh          Windows: native overlay + helper (MinGW-w64), Electron app, NSIS installer
#                       Linux:   AppImage + Arch/CachyOS pacman package
#   ./build.sh win | linux
# Needs: node/npm, x86_64-w64-mingw32-g++, makensis (Windows parts).
set -euo pipefail
cd "$(dirname "$0")"
VERSION=$(node -p "require('./package.json').version")
WHAT=${1:-all}
[ -d node_modules ] || npm install --no-audit --no-fund

if [ "$WHAT" = all ] || [ "$WHAT" = win ]; then
  # keep the native version in step with package.json
  sed -i "s/#define FJORDPULSE_VERSION L\"[0-9.]*\"/#define FJORDPULSE_VERSION L\"$VERSION\"/" native/src/common.h
  IFS=. read -r MA MI PA <<< "$VERSION"
  sed -i "s/^FILEVERSION .*/FILEVERSION $MA,$MI,$PA,0/; s/^PRODUCTVERSION .*/PRODUCTVERSION $MA,$MI,$PA,0/; s/\"FileVersion\", \"[0-9.]*\"/\"FileVersion\", \"$VERSION\"/; s/\"ProductVersion\", \"[0-9.]*\"/\"ProductVersion\", \"$VERSION\"/" native/res/version.rc.inc
  O=native/obj; N=dist/native; mkdir -p $O $N
  CXX="x86_64-w64-mingw32-g++ -std=c++20 -O2 -Wall -Wno-cast-function-type -Wno-unused-parameter -municode"
  x86_64-w64-mingw32-windres -I native/res native/res/overlay.rc -O coff -o $O/overlay_res.o
  x86_64-w64-mingw32-windres -I native/res native/res/ctl.rc -O coff -o $O/ctl_res.o
  for f in config frames sensors overlay ctl; do $CXX -c native/src/$f.cpp -o $O/$f.o; done
  LIBS="-static -s -lole32 -luuid -lshell32 -ladvapi32 -luser32 -lgdi32"
  $CXX -mwindows -o "$N/Fjordpulse Overlay.exe" $O/overlay.o $O/config.o $O/frames.o $O/sensors.o $O/overlay_res.o -ld2d1 -ldwrite -lpdh -lshcore $LIBS
  $CXX -mconsole -o "$N/fjordpulse-ctl.exe" $O/ctl.o $O/config.o $O/ctl_res.o $LIBS
  npx electron-builder --win dir --x64 --publish never
  makensis -V2 -INPUTCHARSET UTF8 "-DVERSION=$VERSION" installer/fjordpulse.nsi
fi
if [ "$WHAT" = all ] || [ "$WHAT" = linux ]; then
  npx electron-builder --linux --publish never
fi
ls -la dist | grep -E 'Setup|AppImage|pkg\.tar' || true
