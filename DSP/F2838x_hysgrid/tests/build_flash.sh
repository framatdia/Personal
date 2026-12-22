#!/usr/bin/env bash
# Compila y graba los nucleos indicados (por defecto los tres).  Uso: tests/build_flash.sh [cpu1 cpu2 cm]
cd "$(dirname "$0")/.."; T=("${@:-cpu1}"); [ $# -eq 0 ] && T=(cpu1 cpu2 cm)
for t in "${T[@]}"; do bash build/build.sh $t DEV_TYPHOON > build/out/$t.log 2>&1 & done; wait
for t in "${T[@]}"; do grep -q "^-->" build/out/$t.log || { cat build/out/$t.log; exit 1; }; done
L=$(IFS=+; echo "${T[*]}")
/c/ti/ccs1281/ccs/ccs_base/scripting/bin/dss.bat tests/dss/flash.js "$(cygpath -m "$PWD")/build/out" $L 2>&1 | grep -v SLF4J
