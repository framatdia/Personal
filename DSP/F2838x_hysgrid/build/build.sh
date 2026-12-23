#!/usr/bin/env bash
#============================================================================
#  build.sh  -  Compila y enlaza los tres núcleos desde línea de comandos
#               (sin CCS). Pensado para Git Bash en Windows.
#
#  Uso:  build/build.sh [cpu1|cpu2|cm|all] [DEVICE]
#        DEVICE: DEV_TYPHOON (por defecto), DEV_ARMARIO_1, DEV_ARMARIO_2...
#  Salida: build/out/<núcleo>/<núcleo>.out (+ .map)
#
#  Ejemplos:
#     build/build.sh                       los tres, para el banco de Typhoon
#     build/build.sh all DEV_ARMARIO_1     los tres, para el armario 1
#     build/build.sh cpu2                  sólo CPU2
#  Al tocar common/ o ctrl_lib/ hay que recompilar los tres.
#  Un .c nuevo en ctrl_lib/, c28x_common/, cpu1/, cpu2/ o cm/ entra solo; en los
#  proyectos de CCS hay que añadirlo a mano (ccs/*.projectspec).
#
#  Rutas de las herramientas: se pueden cambiar con variables de entorno.
#============================================================================
set -euo pipefail

CCS=${CCS:-/c/ti/ccs1281/ccs}
C2KW=${C2KW:-/c/ti/c2000/C2000Ware_6_00_01_00}
CGT_C28=${CGT_C28:-$CCS/tools/compiler/ti-cgt-c2000_22.6.1.LTS}
CGT_ARM=${CGT_ARM:-$CCS/tools/compiler/ti-cgt-arm_20.2.7.LTS}

TARGET=${1:-all}
DEV=${2:-DEV_TYPHOON}

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=$ROOT/build/out
DEVSUP=$C2KW/device_support/f2838x/common
DLIB=$C2KW/driverlib/f2838x/driverlib
DLIB_CM=$C2KW/driverlib/f2838x/driverlib_cm
LWIP=$C2KW/libraries/communications/Ethernet/third_party/lwip

C28_FLAGS="-v28 -ml -mt --float_support=fpu64 --tmu_support=tmu0 --fp_mode=relaxed
           --abi=eabi -O2 --opt_for_speed=4 --float_operations_allowed=32
           -g --diag_warning=225 --display_error_number --diag_suppress=10063
           --define=_FLASH --define=DEVICE=$DEV"

C28_INC="-I$ROOT/ti_support -I$CGT_C28/include -I$DLIB -I$DEVSUP/include
         -I$ROOT/common -I$ROOT/ctrl_lib -I$ROOT/c28x_common"

build_c28 () {   # $1 = cpu1 | cpu2
    local core=$1 CORE=${1^^}
    local dir=$OUT/$core
    mkdir -p "$dir/obj"
    local srcs=( "$ROOT"/common/app_config.c "$ROOT"/common/calib.c
                 "$ROOT"/ctrl_lib/*.c "$ROOT"/c28x_common/*.c "$ROOT"/$core/*.c
                 "$ROOT"/ti_support/device.c "$DEVSUP"/source/f2838x_codestartbranch.asm )
    echo "=== $CORE ($DEV) ==="
    for f in "${srcs[@]}"; do
        "$CGT_C28/bin/cl2000" $C28_FLAGS --define=$CORE $C28_INC -I"$ROOT/$core" \
            --obj_directory="$dir/obj" -c "$f"
    done
    "$CGT_C28/bin/cl2000" $C28_FLAGS --define=$CORE -z \
        -m"$dir/$core.map" -o "$dir/$core.out" \
        --stack_size=0x3F8 --heap_size=0 --warn_sections --rom_model \
        --reread_libs --entry_point=code_start \
        -i"$CGT_C28/lib" -i"$CGT_C28/include" \
        "$dir"/obj/*.obj "$ROOT/cmd/${core}_flash.cmd" \
        "$DLIB/ccs/Debug/driverlib.lib" -llibc.a
    echo "--> $dir/$core.out"
}

build_cm () {
    local dir=$OUT/cm
    mkdir -p "$dir/obj"
    local flags="-mv7M4 --code_state=16 --float_support=none -me -O2 -g
                 --abi=eabi --define=_FLASH --define=DEVICE=$DEV --display_error_number --define=ccs
                 --gen_func_subsections=on"
    local inc="-I$CGT_ARM/include -I$DLIB_CM -I$DLIB_CM/.. -I$DEVSUP/include -I$ROOT/common -I$ROOT/cm
               -I$LWIP -I$LWIP/lwip-2.1.2 -I$LWIP/lwip-2.1.2/src/include -I$LWIP/ports/C2000/include"
    local srcs=( "$ROOT"/cm/*.c "$DEVSUP"/source/cm.c
                 "$LWIP"/utils/lwiplib.c "$LWIP"/driver/ethernet.c "$LWIP"/ports/C2000/netif/f2838xif.c )   # cm/startup_cm.c: copia corregida
    echo "=== CM ($DEV) ==="
    for f in "${srcs[@]}"; do
        "$CGT_ARM/bin/armcl" $flags $inc --obj_directory="$dir/obj" -c "$f"
    done
    "$CGT_ARM/bin/armcl" $flags -z -m"$dir/cm.map" -o "$dir/cm.out" \
        --stack_size=0x1000 --heap_size=0 --warn_sections --rom_model --reread_libs \
        -i"$CGT_ARM/lib" -i"$CGT_ARM/include" \
        "$dir"/obj/*.obj "$ROOT/cmd/cm_flash.cmd" \
        "$DLIB_CM/ccs/Debug/driverlib_cm.lib" -llibc.a
    echo "--> $dir/cm.out"
}

case $TARGET in
    cpu1) build_c28 cpu1 ;;
    cpu2) build_c28 cpu2 ;;
    cm)   build_cm ;;
    all)  build_c28 cpu1; build_c28 cpu2; build_cm ;;
    *)    echo "uso: $0 [cpu1|cpu2|cm|all] [DEVICE]"; exit 1 ;;
esac
