#!/bin/bash
# server_packages.sh: both Linux servers (PC, and 64-bit ARM: Raspberry Pi, Orange Pi) as AppImages -> installer/Output. As root in WSL.
cd "$(dirname "$0")/appimage" || exit 1; J=${J:-/root/jammy}; r=0; g=../../../scripts/appimagetool_gzip.sh; [ -f $g ] && { tr -d '\r' < $g > /root/tools/appimagetool_gzip.sh; chmod +x /root/tools/appimagetool_gzip.sh; export APPIMAGETOOL=/root/tools/appimagetool_gzip.sh; }
mountpoint -q $J/mnt/c || mount --bind /mnt/c $J/mnt/c; mountpoint -q $J/proc || mount -t proc proc $J/proc; mountpoint -q $J/dev || mount --bind /dev $J/dev
for a in x86_64 aarch64; do (export ARCH=$a; bash jammy_build.sh > /tmp/cvs2_$a.log 2>&1 && bash build_appimage.sh >> /tmp/cvs2_$a.log 2>&1; echo $? > /tmp/cvs2_$a.rc) & done; wait
for a in x86_64 aarch64; do echo "== $a exit $(cat /tmp/cvs2_$a.rc)"; [ "$(cat /tmp/cvs2_$a.rc)" = 0 ] || { tail -20 /tmp/cvs2_$a.log; r=1; }; done
for x in cvs2-lobby-jbuild cvs2-lobby-jbuild-aarch64; do n=$(grep -ao "GLIBC_2\.[0-9]*" $J/root/$x/cvs2_lobby | sort -u -t. -k2 -n | tail -1); echo "$x needs $n"; [ "${n#GLIBC_2.}" -le 35 ] || r=1; done; exit $r
