#!/bin/bash
# Regenerate the recompiled C for one or more regions, side by side:  bash scripts/regen.sh usa [japan europe korea]
# Needs discs/<region>/ (scripts/extract.sh). Extra function entry points: config/seeds_<region>.json.
# Each region has its own copy of the tools in work/<region>, because they write their results beside themselves.
cd "$(dirname "$0")/.." || exit 1
one() {
  k=$1; W=work/$k; L=$PWD/logs/$k; D=$k; [ $k = usa ] && D=usatu     # USA: the updated default.xbe (src/cvs2_update.h)
  X=../../discs/$D/default.xbe
  mkdir -p $W logs; rm -rf $W/tools.new; cp -r toolkit/xboxrecomp/tools $W/tools.new
  rm -rf $W/tools $W/templates; mv $W/tools.new $W/tools; cp -r toolkit/xboxrecomp/templates $W/templates
  seeds=(); [ -s config/seeds_$k.json ] && seeds=(--seed-functions ../../config/seeds_$k.json)
  ( cd $W
    step() { n=$1; shift; "$@" > $L.$n.out 2>&1 || { echo "$k: $n FAILED, see $L.$n.out"; exit 1; }; }
    [ -f ../../discs/$D/default_analysis.json ] || step xbe py -3.12 -m tools.xbe_parser $X --json ../../discs/$D/default_analysis.json
    step disasm py -3.12 -m tools.disasm $X --text-only -v --force --extra-sections D3D,D3DX,XGRPH,DSOUND,XNET,XONLINE,XPP "${seeds[@]}"
    step funcid py -3.12 -m tools.func_id $X -v
    step abi py -3.12 -m tools.abi_analysis $X -v
    rm -rf gen; mkdir gen
    step recomp py -3.12 -m tools.recomp $X --all --split 250 --gen-dir gen --game-name "Capcom vs. SNK 2 EO ($k)"
    # The sync ID counts these titles too. 0.1.0 has the Korean one in its .c files (the update is the Korean program), so it stays
    [ $k = usa ] && sed -i "2s/(usa)/(korea)/" gen/*.c; true
  ) && py -3.12 scripts/patch_gen.py $k
}
for r in "${@:-usa}"; do one $r & p+=($!); done
rc=0; for x in "${p[@]}"; do wait $x || rc=1; done; exit $rc
