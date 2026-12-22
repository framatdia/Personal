#!/bin/bash
# Bateria completa.  Uso: tests/hil/todo.sh   (tarda unos 35 min)
# Necesita la controlCARD por USB, el HIL101 por USB y el firmware DEV_TYPHOON grabado (tests/build_flash.sh).
cd "$(dirname "$0")/../.."; PY="/c/Program Files/Typhoon HIL Control Center 2026.4/python3_portable/python.exe"; LOG=tests/results/bateria.log
[ "$1" = "seguir" ] || : > $LOG
# El HIL101 pierde a veces el USB a mitad de un ensayo: en ese caso se repite entero, una sola vez.
corre() { echo "### $*" | tee -a $LOG; timeout 420 "$PY" -u tests/hil/"$@" 2>&1 | grep -vE '^ *$|^HIL |REQUIRED|Please|Forced|not loaded' | tee -a $LOG; return ${PIPESTATUS[0]}; }
t() { corre "$@" || { echo "### REPETIDO (el anterior no termino)" | tee -a $LOG; sleep 45; corre "$@"; }; }
if [ "$1" != "seguir" ]; then
t hil_config.py 1; t t01_dsp.py 40; t t02_io.py; t t03_matriz.py; t t04_ao2.py; t t07_prot.py; t t10_arranque.py
fi
t hil_config.py 3
for c in 1 2; do t t05_ctrl.py $c 2 3 8 4 15 16 12 13 14 11; t t06_isla.py $c; t t08_ext.py $c; done
for c in 1 2; do for p in modos extra red; do t t12_arranque_isla.py $c $p; done; done
t t11_pvc.py; t t09_b2b.py; t hil_config.py 1
echo "### FIN" | tee -a $LOG
