#!/bin/bash
# The Linux player package: CvS2-Recomp-<VER>-x86_64.AppImage (+ .sha256). Run in Ubuntu 22.04 (glibc 2.35: distros from 2022
# on, SteamOS 3): build it there.
#   VER  0.1.0     OUT  where it goes     SDL3_BUILD  SDL3's build folder     APPIMAGETOOL, APPIMAGE_RUNTIME
#   SYNC_ID  the Windows release's sync ID: a package with another one is refused
#   UPDATE   where an update tool finds the next one; the .zsync made with it goes beside the AppImage in the release
# As the AppImage catalog asks (github.com/AppImage/appimage.github.io): no "linux" in the name, nothing newer than glibc 2.35, a window
# without network, graphics card or game files, update information.
# Not inside: the Vulkan loader and drivers, X11, Wayland, PipeWire (SDL3 opens the system's), and the game's files.
set -e
SRC=$(cd "$(dirname "$0")/../.." && pwd)
VER=${VER:?the version, as 0.1.0}; OUT=${OUT:-/root/cvs2out}; UPDATE=${UPDATE-gh-releases-zsync|dalves408|CapVSnk2EO-XB|latest|CvS2-Recomp-*-x86_64.AppImage.zsync}; SB=${SDL3_BUILD:-/root/SDL3-3.4.20/build}; W=$SRC/b_release
TOOL=${APPIMAGETOOL:-/root/tools/appimagetool-x86_64.AppImage}; RT=${APPIMAGE_RUNTIME:-/root/tools/runtime-x86_64}
NAME=CvS2-Recomp-$VER-x86_64.AppImage
mkdir -p "$OUT"
trap 'rm -rf "$(dirname "${A:-/nonexistent/x}")"' EXIT
CC=clang-15 CXX=clang++-15 cmake -S "$SRC/port" -B "$W" -G Ninja -DCMAKE_BUILD_TYPE=Release -DSDL3_DIR="$SB" -DCVS2_RELEASE=ON -DCVS2_VERSION="$VER" > "$OUT/cfg.log" 2>&1 \
    && nice cmake --build "$W" -j "${J:-10}" > "$OUT/bld.log" 2>&1 || { tail -5 "$OUT/cfg.log"; grep -m20 "error:\|undefined" "$OUT/bld.log"; exit 1; }

A=$(mktemp -d)/CvS2-Recomp.AppDir; S=$A/usr/share/cvs2-recomp; D=$A/usr/share/doc/cvs2-recomp
mkdir -p "$A/usr/bin" "$A/usr/lib" "$S" "$D" "$A/usr/share/fonts"
cp "$W/cvs2_recomp" "$A/usr/bin/"; cp -L "$SB/libSDL3.so.0" "$A/usr/lib/"
strip --strip-debug "$A/usr/bin/cvs2_recomp"; strip --strip-unneeded "$A/usr/lib/libSDL3.so.0"
patchelf --set-rpath '$ORIGIN/../lib' "$A/usr/bin/cvs2_recomp"
cp -r "$SRC/borders" "$S/"
cp /usr/share/fonts/truetype/dejavu/DejaVuSans{,-Bold}.ttf "$A/usr/share/fonts/"      # for a system without fonts
cp "${SB%/build}/LICENSE.txt" "$D/SDL3-LICENSE.txt"; [ ! -f "$SRC/LICENSE" ] || cp "$SRC/LICENSE" "$SRC/CREDITS.md" "$D/"
cp "$SRC/third_party/core_math/LICENSE" "$D/CORE-MATH-LICENSE.txt"
[ -f /usr/share/doc/fonts-dejavu-core/copyright ] && cp -L /usr/share/doc/fonts-dejavu-core/copyright "$D/DejaVu-LICENSE.txt"
cat > "$A/AppRun" <<'R'
#!/bin/sh
APPDIR=${APPDIR:-$(dirname "$(readlink -f "$0")")}; export APPDIR
exec "$APPDIR/usr/bin/cvs2_recomp" "$@"
R
cat > "$A/cvs2-recomp.desktop" <<'R'
[Desktop Entry]
Type=Application
Name=Capcom vs. SNK 2 EO Recomp
Comment=Capcom vs. SNK 2 EO, from your own disc
Exec=AppRun
Icon=cvs2-recomp
Terminal=false
Categories=Game;
StartupWMClass=cvs2_recomp
R
convert "$SRC/resources/cvs2.ico" -delete 1--1 -resize 256x256 "$A/cvs2-recomp.png" 2>/dev/null || true
python3 - "$SRC/resources/cvs2.ico" "$A/cvs2-recomp.png" <<'PY' || true
import struct, sys                      # the icon's largest picture, when it is a PNG already
d = open(sys.argv[1], 'rb').read(); n = struct.unpack_from('<H', d, 4)[0]
e = max((struct.unpack_from('<BBBBHHII', d, 6 + 16 * i) for i in range(n)), key=lambda x: x[0] or 256)
p = d[e[7]:e[7] + e[6]]
if p[:4] == b'\x89PNG': open(sys.argv[2], 'wb').write(p)
PY
SYNC=$(python3 "$SRC/scripts/build_id.py" --shared "$A/usr/bin/cvs2_recomp")
[ "${SYNC_ID:-$SYNC}" = "$SYNC" ] || { echo "this game's sync ID is $SYNC, not $SYNC_ID: it could not play the other systems' games"; exit 1; }
chmod 755 "$A/AppRun" "$A/usr/bin/cvs2_recomp"
python3 "$SRC/scripts/recomplauncher_manifest.py" --linux > "$A/recomplauncher.json" || exit 1      # recomplauncher.com/sdk
bad=$(for f in "$A/usr/bin/cvs2_recomp" "$A/usr/lib/libSDL3.so.0"; do readelf --version-info -W "$f" | grep -o "GLIBC_2\.[0-9]*" | sort -t. -k2 -n -u | tail -1; done | awk -F. '$2 > 35')
[ -z "$bad" ] || { echo "needs a glibc newer than 2.35: $bad"; exit 1; }
cd "$OUT"; rm -f "$NAME" "$NAME.zsync"
ARCH=x86_64 "$TOOL" --appimage-extract-and-run --no-appstream --runtime-file "$RT" \
    ${UPDATE:+-u "$UPDATE"} "$A" "$NAME" > "$OUT/tool.log" 2>&1 || { tail "$OUT/tool.log"; exit 1; }
sha256sum "$NAME" > "$NAME.sha256"; ls -la "$NAME"*; echo "Sync ID $SYNC"
