#!/bin/bash
# Unpack the disc images that are in this folder into discs/<region>; the port needs only the USA one. The ISOs are only read.
R="$(cd "$(dirname "$0")/.." && pwd -W)"; cd "$R/toolkit/xboxrecomp" || exit 1
x() { [ -f "$R/$2.iso" ] || return 0; mkdir -p "$R/discs/$1"; py -3.12 -m tools.xiso unpack "$R/$2.iso" -o "$R/discs/$1"; }
x usa "Capcom vs. SNK 2 EO (USA)"; x japan "Capcom vs. SNK 2 EO (Japan)"
x europe "Capcom vs. SNK 2 EO - Mark of the Millennium 2001 (Europe)"; x korea "Capcom vs. SNK 2 EO - Mark of the Millennium 2001 (Korea)"
