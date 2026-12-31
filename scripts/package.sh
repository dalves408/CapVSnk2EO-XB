#!/bin/bash
# package.sh: the Windows packages from build/Release and build_lobby/Release as they are -> installer/Output:
#   CvS2-Setup-<version>.exe (installer/cvs2.iss), CvS2-v<version>-Windows-x64.zip (the same, to unpack, and RecompLauncher's: recomplauncher.com/sdk), each with its .sha256.
#   The version is lobby/lobby_version.h's. Linux and Android: port/linux/build_appimage.sh, port/android/build_apk.sh; the servers: lobby/packaging.
cd "$(dirname "$0")/.." || exit 1; V=$(grep -o '"[0-9.]*"' lobby/lobby_version.h | tr -d '"'); OUT=installer/Output; mkdir -p $OUT
ISCC=${ISCC:-$LOCALAPPDATA/Programs/Inno Setup 6/ISCC.exe}
for f in build/Release/{cvs2_usa.exe,cvs2_import.exe,cvs2_texture_download.exe,"Setup Insignia.exe",SDL3.dll} build_lobby/Release/{cvs2_server.exe,cvs2_server_cli.exe}; do [ -s "$f" ] || { echo "missing: $f"; exit 1; }; done
MSYS2_ARG_CONV_EXCL="*" "$ISCC" /Q "/DAppVersion=$V" "$(cygpath -w installer/cvs2.iss)" || exit 1
D=work/package/CvS2; rm -rf work/package; mkdir -p "$D/borders" "$D/Game Files"
cp build/Release/cvs2_usa.exe $D/cvs2_recomp.exe; cp build/Release/{cvs2_import.exe,cvs2_texture_download.exe,"Setup Insignia.exe",SDL3.dll} build_lobby/Release/{cvs2_server.exe,cvs2_server_cli.exe} $D/; cp borders/* $D/borders/
sed 's/$/\r/' docs/PLAYER_GUIDE.md > "$D/Player Guide.txt"; sed 's/$/\r/' CREDITS.md > $D/Credits.txt; [ -f LICENSE ] && sed 's/$/\r/' LICENSE > $D/License.txt
printf 'Put the disc image of your USA copy of the game here (.iso or .xiso), then start cvs2_recomp.exe.\r\n' > "$D/Game Files/Put your disc image here.txt"
py -3.12 scripts/recomplauncher_manifest.py > $D/recomplauncher.json || exit 1
rm -f $OUT/CvS2-v$V-Windows-x64.zip; (cd $D && py -3.12 - "../../../$OUT/CvS2-v$V-Windows-x64.zip" <<'P'
import sys,os,zipfile
with zipfile.ZipFile(sys.argv[1],"w",zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for d,_,F in os.walk("."):
        for f in F: z.write(os.path.join(d,f),os.path.relpath(os.path.join(d,f),"."))
P
) || exit 1
# nothing of the game may be in a package
unzip -l $OUT/CvS2-v$V-Windows-x64.zip | grep -i "default.xbe\|\.afs\|\.xbx\|eeprom\|DiskConfig" && { echo "GAME OR CONSOLE FILES IN THE PACKAGE"; exit 1; }
cd $OUT; for f in CvS2-Setup-$V.exe CvS2-v$V-Windows-x64.zip; do sha256sum $f > $f.sha256; ls -la $f; done
