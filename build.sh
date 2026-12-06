#!/usr/bin/env bash
# Builds Fjordpulse for Windows (x64) with MinGW-w64 and packs the NSIS installer.
# Needs: x86_64-w64-mingw32-g++, windres, makensis, python3.
set -euo pipefail
cd "$(dirname "$0")"
VERSION=$(grep -oP 'FJORDPULSE_VERSION L"\K[0-9.]+' src/common.h)
CXX="x86_64-w64-mingw32-g++ -std=c++20 -O2 -Wall -Wno-cast-function-type -Wno-unused-parameter -municode"
mkdir -p build dist
python3 - <<'PY'
import json
html = open('ui/app.html', encoding='utf-8').read()
themes = json.load(open('ui/themes.json', encoding='utf-8'))
open('build/app.html', 'w', encoding='utf-8').write(html.replace('/*THEMES*/[]', json.dumps(themes, separators=(',', ':'))))
PY
x86_64-w64-mingw32-windres -I res res/overlay.rc -O coff -o build/overlay_res.o
x86_64-w64-mingw32-windres -I res res/app.rc -O coff -o build/app_res.o
for f in config frames sensors overlay app; do $CXX -c src/$f.cpp -o build/$f.o; done
LIBS_COMMON="-static -s -mwindows -lole32 -luuid -lshell32 -ladvapi32 -luser32 -lgdi32"
$CXX -o "dist/Fjordpulse Overlay.exe" build/overlay.o build/config.o build/frames.o build/sensors.o build/overlay_res.o \
  -ld2d1 -ldwrite -lpdh -lshcore $LIBS_COMMON
$CXX -o "dist/Fjordpulse.exe" build/app.o build/config.o build/app_res.o \
  -lws2_32 -lbcrypt -lwinhttp -lcomdlg32 $LIBS_COMMON
makensis -V2 -INPUTCHARSET UTF8 "-DVERSION=$VERSION" installer/fjordpulse.nsi
ls -la dist
