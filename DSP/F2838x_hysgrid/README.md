# F2838x_hysgrid — firmware del armario (2 convertidores de 4 ramas)

Firmware para la nueva placa de control (F28384D) y para el banco de pruebas de
Typhoon HIL (controlCARD F28388D). La arquitectura se explica en
[../ARQUITECTURA_F2838x.md](../ARQUITECTURA_F2838x.md).

| Documento | Para qué |
|---|---|
| [tests/docs/manual_uso.pdf](tests/docs/manual_uso.pdf) | **Manual de uso**: todos los parámetros y archivos, y cómo añadir un controlador o un equipo |
| [tests/docs/guia_ensayos.pdf](tests/docs/guia_ensayos.pdf) | **Guía de los ensayos**: cómo repetirlos a mano con Typhoon y CCS |
| [tests/informe/informe.pdf](tests/informe/informe.pdf) | Resultados de los ensayos en el HIL |

Este README es un resumen del manual.

## Reparto entre núcleos

| Núcleo | Qué hace | Archivos |
|---|---|---|
| CPU1 (C28x, 200 MHz) | Arranque, pines, ADC, protecciones HW (CMPSS, PPB, X-BAR), control del **convertidor 1** (ePWM1..4), supervisor de 1 kHz | `cpu1/` |
| CPU2 (C28x, 200 MHz) | Control del **convertidor 2** (ePWM5..8). Recibe las medidas de CPU1 por MSGRAM en cada ciclo | `cpu2/` |
| CM (Cortex-M4, 125 MHz) | CAN-A y Ethernet UDP (consignas y estado) | `cm/` |

El ciclo de control es de 20 kHz: el ADC se dispara en CTR = 0 y CTR = PRD de
ePWM1, con f_sw = 10 kHz up-down. El DMA lleva los resultados del ADC a GS RAM y
los índices de modulación a los comparadores. La ISR entra 2.05 µs después del
cero o del pico de la portadora.

**Reloj**: oscilador interno INTOSC2 (10 MHz), porque el cristal de la placa está
mal rutado. SYSCLK 200 MHz, CM y Ethernet 125 MHz. TI garantiza el INTOSC2 a
±3 % en todo el margen de temperatura, y el CAN a 1 Mbit/s solo tolera unos
±0.8 %: a temperatura ambiente funciona, pero en el armario conviene bajar la
velocidad del CAN o corregir el cristal.

## Estructura

```
common/        Configuración y datos compartidos por los 3 núcleos
  app_config.h/.c   <-- ARCHIVO DE CONFIGURACIÓN GENERAL
  calib.h/.c        Calibración de cada canal del ADC, por equipo (DEVICE)
  board_pins.h      Pinout de la placa del armario y del Typhoon
  ipc_shared.h      Estructuras en MSGRAM (CPU1<->CPU2, CPU1<->CM)
ctrl_lib/      Controladores (C puro, sin periféricos; los usan CPU1 y CPU2)
c28x_common/   Driver de PWM de un convertidor y su máquina de estados
cpu1/ cpu2/ cm/  Programa de cada núcleo
cmd/           Enlazado en flash de cada núcleo
ti_support/    device.c/.h propios: reloj interno INTOSC2
tests/         Modelos y paneles de Typhoon, ensayos, resultados e informe
tests/docs/    Manual de uso, guía de ensayos y ejemplo de controlador nuevo
ccs/           Proyectos de CCS (.projectspec)
build/build.sh Compilación por línea de comandos (sin CCS)
```

## Cómo configurar

Todo está en `common/app_config.h`.

### 1. Equipo (`DEVICE`)

```c
#define DEVICE   DEV_TYPHOON     /* DEV_TYPHOON, DEV_ARMARIO_1, DEV_ARMARIO_2, DEV_ARMARIO_3 */
```

Igual que en el código antiguo, `DEVICE` selecciona:

- **El pinout**: `BOARD_TYPHOON` o `BOARD_ARMARIO`, en `common/board_pins.h`.
- **La calibración** de cada canal: la fila `g_calib_table[DEVICE]` en `common/calib.c`.
- **La inductancia, la capacidad y el límite de corriente** por defecto, en `app_config.c`.
- **El nodo CAN**, con `DEVICE_CAN_NODE()`.

También se puede pasar sin tocar el archivo: `build/build.sh all DEV_ARMARIO_2`.
Para añadir un equipo: un `DEV_xxx` nuevo, subir `DEV_COUNT` y añadir su fila de
calibración.

### 2. Controlador, convertidores y ganancias

Las opciones de tiempo de ejecución están en la variable global `g_cfg`. Sus
valores por defecto son los `#define` de la parte B de `app_config.h`:

| Qué | Por defecto | En tiempo de ejecución |
|---|---|---|
| Convertidores activos | `CONV_MASK_DEFAULT 0x3` (1 = sólo conv.1, 2 = sólo conv.2, 3 = ambos) | `g_cfg.conv_mask` |
| Controlador | `CONV1_CTRL_DEFAULT`, `CONV2_CTRL_DEFAULT` (`CTRL_xxx`, mismos números que el código antiguo) | `g_cfg.conv[k].ctrl_mode`, o por CAN |
| 3 ó 4 hilos | `CONV_WIRES_DEFAULT` | `g_cfg.conv[k].wires` |
| Inyección de secuencia cero | `MODULATION_DEFAULT` | `g_cfg.conv[k].modulation` |
| PFR / PVC | `PFR_DEFAULT`, `PVC_DEFAULT` | `g_cfg.conv[k].pfr_en / pvc_en` |
| Arranque en isla con la barra muerta | `BLACK_START_DEFAULT` (0 = no permitido) | `g_cfg.conv[k].bstart_en` |
| Ganancias y límites | `gains_default()` en `app_config.c` | `g_cfg.conv[k].g.xxx` |

Para cambiar algo **en caliente desde CCS** (ventana Expressions, en CPU1):

1. Modificar el campo, por ejemplo `g_cfg.conv[0].g.cc_kp = 8`.
2. Incrementar `g_cfg.seq` en 1, o llamar a `cfg_commit()`.

El supervisor detecta el cambio y lo lleva al convertidor 1 (CPU1) y al 2 (CPU2,
por MSGRAM). Las ganancias se aplican en el siguiente ciclo. **Un cambio de
controlador sólo se aplica con el convertidor parado.** Si está en marcha se
queda pendiente y se aplica al parar (`g_cfg1_refused` y
`g_ipc_c2_c1.cfg_refused` lo indican).

Controladores incluidos: 1 OPEN_LOOP, 2 CC_DQ, 3 CC_PQ, 4 PI_VSG_CC, 8 CC_AB (PR),
10 VC_DQ, 11 STATCOM, 12/13/14 swing (OL/VC/CC), 15 PI_VSG_VC, 16 PI_VSG_OL. Los
modos DC/DC 5–7 del código antiguo no se han portado: el hardware nuevo no los
usa.

### Arranque en isla

Con `bstart_en = 1` los modos 12, 13, 15 y 16 pueden dar marcha sin tensión en el
PCC. La tensión interna sube desde 0 a `g.ramp_v_pu_s` (1 pu/s por defecto).
Durante la rampa y 0.1 s más no actúan los lazos de reactiva ni la protección de
subtensión; las demás, sí. Si al dar marcha hay red, el arranque es el de siempre.

- Los modos 15 y 16 necesitan además `pfr_en = 1`: sin P-f la frecuencia de la
  isla no tiene equilibrio. Si falta, no arrancan y dan el motivo 13.
- Con tensión entre el 10 % y el mínimo de protección no se da marcha (motivo 2).
- Los modos 4 y 14 (corriente virtual) no son estables en isla con carga
  resistiva, y siguen exigiendo red.
- No hay resincronización: si la red vuelve con la isla en marcha, no se debe
  cerrar el interruptor.

### 3. Parámetros de compilación (parte A de `app_config.h`)

- `F_SW_HZ` (10 kHz) y `DEADTIME_NS` (1 µs).
- `EXT_SYNC_IN` y `EXT_SYNC_OUT`: sincronismo de PWM entre armarios.
- `HW_TRIP_I_PHASE_A`, `HW_TRIP_I_DC_A`, `HW_TRIP_VDC_V`: umbrales de los
  disparos por hardware. Se pasan a cuentas con la calibración del equipo.

## Operar sin maestro CAN (depuración)

**Conectar CCS antes de dar marcha**: al conectar, CPU1 se para, y un convertidor
en marcha acaba en fallo 9.

En CPU1, desde Expressions:

```
g_local_enable = 1
g_local.p_ref_pu[0] = 0.2
g_local.flags = 0x3        (START_FSM | START_AC1)   -> arranca el conv.1
g_local.flags = 0x41       (START_FSM | RESET)       -> rearme tras un fallo
```

Bits de `flags` (`CMF_xxx` en `ipc_shared.h`): 0x1 START_FSM, 0x2 START_AC1,
0x4 START_AC2, 0x8 SYNC, 0x10 ENABLE_P_REF, 0x20 START_PRIMARY, 0x40 RESET.

Variables útiles:

- `g_fsm1.state` / `g_fsm1.fault`, y `g_ipc_c2_c1.state` / `fault` para el conv.2.
- `g_ctx1.mon`: P, Q, ω, Vrms, Irms.
- `g_phys[]`: todas las medidas escaladas.
- `g_isr_cycles` y `g_ipc_c2_c1.isr_cycles`: duración de la ISR. Con 20 kHz el presupuesto es de 10 000 ciclos.
- `g_trip_status`: qué comparador o PPB disparó.
- `g_log` / `g_log_data[]`: registrador de 8 variables × 1000 muestras (`cpu1/dbg_log.c`).
- `g_sync_min[]` / `g_sync_max[]`: retardo entre el evento de la PWM y la ISR (cuentas de 10 ns).

Códigos de fallo: 1 sobrecorriente, 2 subtensión AC, 3 sobretensión AC,
4 subfrecuencia, 5 sobrefrecuencia, 6 driver, 7 subtensión DC, 8 sobretensión DC,
9 disparo HW, 10 timeout CAN, 11 IPC (CPU2 caída), 12 seta, 13 configuración.

## Compilar

**Con CCS 12.8**: *File > Import > CCS Projects*, carpeta `ccs/`, e importar
`hysgrid_cpu1`, `hysgrid_cpu2` y `hysgrid_cm`. Los fuentes se enlazan, no se
copian. Los proyectos vienen para el F28388D (Typhoon). Para la placa se cambia
el dispositivo a F28384D en las propiedades del proyecto.

**Por línea de comandos** (Git Bash):

```
build/build.sh all                 # Typhoon
build/build.sh cpu1 DEV_ARMARIO_1  # sólo CPU1, armario 1
```

Las salidas quedan en `build/out/<núcleo>/<núcleo>.out`.

Para cargar: CPU1 arranca a CPU2 y al CM desde flash (`Device_bootCPU2` /
`Device_bootCM`). En CCS se cargan los tres `.out` y se ejecuta CPU1. Si CPU2 no
responde en 2 s, CPU1 sigue solo (`g_cpu2_boot_ok = 0`) y el conv.2 queda en
fallo IPC.

## Memoria compartida

Cada MSGRAM se reparte en dos mitades:

- **Mitad baja**: para la driverlib de IPC.
- **Mitad alta**: para las estructuras de `ipc_shared.h`, a dirección fija. Por
  ejemplo, CPU1 0x039400 equivale a CM 0x20080800.

Así los dos lados ven las estructuras en el mismo offset (ver
`cmd/cpu1_flash.cmd`). Las estructuras CPU1↔CM sólo llevan campos de 32 bits,
porque el C28x direcciona por palabras de 16 bits y el M4 por bytes.

## Ethernet

UDP con IP fija. El armario es 192.168.0.(20 + DEVICE), escucha órdenes en el
puerto 5001 (trama de 68 bytes, `eth_cmd_t`) y envía su estado cada 10 ms a
192.168.0.10:5002 (`eth_status_t`). Si llegan órdenes por los dos medios manda el
CAN; si el CAN calla 500 ms, toma el relevo Ethernet.

## Ensayos

A mano, con los paneles de `tests/scada/` y el menú de CCS de `tests/ccs/hysgrid.gel`:
[tests/docs/guia_ensayos.pdf](tests/docs/guia_ensayos.pdf). Con los scripts (Git Bash):

```
tests/build_flash.sh          # compila para el Typhoon y graba los tres núcleos
python tests/hil/thcc.py start    # con el Python de Typhoon: servidor de la API
tests/hil/todo.sh             # batería completa, unos 35 min
```

- `tests/hil/build_models.py` genera y compila los modelos (`tests/models/*.tse`) y
  `build_panels.py`, los paneles y ajustes (`tests/scada/`).
- Los modelos `io_*` usan la configuración 1 del HIL101 («Pro 1») y las plantas, la 3 («Pro 3»)
  (`tests/hil/hil_config.py <id>` la cambia).
- El HIL101 se reinicia a veces si se le carga un modelo mientras recibe tráfico;
  por eso los ensayos dejan antes el DSP en reset.
- **Depurador y CPU2**: después de grabar CPU2, y mientras el depurador siga
  conectado a ese núcleo, no se atiende su interrupción de control. Conectar solo
  CPU1; el estado de CPU2 se ve en `g_ipc_c2_c1`.
- **Arranque sin depurador**: el interruptor de *boot* de la controlCARD tiene que
  estar en Flash (GPIO72 = GPIO84 = 1). Ahora está a 0/0.

## Pendiente de verificar en la placa

- [ ] **CAN con el INTOSC2 en caliente** (ver Reloj).
- [ ] **Fondo de escala**: con 25 A/V el ADC solo ve ±37.5 A, y 20 kVA a 230 V son 41 A
      de pico. O se cambia la ganancia del sensor o se limita la potencia (~16 kVA).
- [ ] **Calibración real** de cada armario: `g_calib_table` en `calib.c`. Ahora
      tiene los valores nominales de los sensores.
- [ ] **Asignación de canales a convertidores**: `g_conv_ch_map` en `calib.c`.
      Se supone IM_1..4 / MV_1..4 → conv.1 e IM_5..8 / MV_5..8 → conv.2.
- [ ] **Polaridad** de la seta de emergencia, de los fallos de driver y del
      enable de los RS-485.
- [ ] **Signo del sensor de neutro.**
- [ ] **Escalado del Typhoon**: los canales analógicos del HIL deben dar 0–3 V
      con el mismo offset de 1.5 V que los sensores. Si no, ajustar la fila
      `DEV_TYPHOON` de `calib.c`.
- [ ] **Protocolo CAN**: es nuevo (`cm/can_proto.h`). Si hay que mantener el del
      maestro actual, sólo cambian `can_proto.c/.h`.

## Cambios respecto al código del F28335

- **Filtro de ω del VSG**: en el código antiguo usaba un estado que nunca se
  actualizaba, así que la protección de frecuencia no actuaba en los modos VSG.
  Ahora es un filtro real.
- **Control αβ (modo 8)**: se corrigió el cálculo de la referencia de corriente
  a partir de P/Q (signo de Q en i_β y denominador).
- **PLL**: arranca en 50 Hz en vez de en 0.
- **Protecciones por hardware nuevas**: comparadores y PPB del ADC actúan sobre
  la PWM sin pasar por software (one-shot trip). El software sigue haciendo
  las mismas comprobaciones que antes.
- **PLL sin tensión**: por debajo del 10 % de la nominal espera a 50 Hz. Antes
  integraba el ruido y la protección de frecuencia impedía arrancar en isla.
- **`cm/startup_cm.c`**: es una copia del de C2000Ware 6.0.1 con los `#include`
  que le faltan (el original no compila).
