# Arquitectura de firmware para la placa de control de armario (TMS320F28384D, depuración en F28388D)

> **Fuentes analizadas**
> - Esquemático `Placa/EsquemasDSP_29_04_2022.pdf` (Noxium, NX-DS-xxx-ET112R0, 28/04/2022, 17 hojas).
> - Código antiguo `DSP/GFORMERS/dsp_hysgrid` (F28335, un convertidor por DSP).
> - Manual de la interfaz Typhoon **HIL DSP 180** (ayuda local de Typhoon HIL Control Center 2026.4).
>
> **Dispositivos:**
> - **Placa del armario:** **F28384D** (en el esquemático, F28384DZWTQR, nFBGA ZWT de 337 bolas).
> - **Banco de depuración:** controlCARD **TMDSCNCD28388D (F28388D)** sobre la Typhoon HIL DSP 180.
>
> Los dos chips comparten encapsulado, asignación de pines y periféricos, salvo EtherCAT y CLB, que sólo tiene el F28388D (ver §6).

---

## Índice

1. [Visión general](#1-visión-general)
2. [Mapa de E/S de la placa (extraído del esquemático)](#2-mapa-de-es-de-la-placa)
3. [Reparto de núcleos](#3-reparto-de-núcleos)
4. [Configuración de periféricos](#4-configuración-de-periféricos)
5. [Migración del código antiguo](#5-migración-del-código-antiguo)
6. [Configuraciones del F28388D (Typhoon) que no valen en el F28384D (placa)](#6-configuraciones-del-f28388d-typhoon-que-no-valen-en-el-f28384d-placa)
7. [Puntos del hardware a verificar](#7-puntos-del-hardware-a-verificar)
8. [Plan de implementación por fases](#8-plan-de-implementación-por-fases)
9. [Resultado de los ensayos en el HIL101](#9-resultado-de-los-ensayos-en-el-hil101-diciembre-de-2026)

---

## 1. Visión general

### 1.1 Qué hay que controlar

Una sola placa controla **dos convertidores DC/AC de 4 columnas** (a, b, c, n) que comparten bus de continua, cada uno con LCL en las fases y L en neutro:

| Recurso | Convertidor 1 | Convertidor 2 | Común |
|---|---|---|---|
| Ramas (semipuentes) | 4 → ePWM1..4 | 4 → ePWM5..8 | — |
| Corrientes AC | IM_1..IM_4 (conector P6) | IM_5..IM_8 (conector P5) | — |
| Tensiones AC | MV_1..MV_4 (conector P6) | MV_5..MV_8 (conector P5) | — |
| Medidas DC | — | — | VM_DC_1, VM_DC_2, IM_DC_1..3 (conector P9) |
| Drivers | Fault/Reset/Enable 1..4 | Fault/Reset/Enable 5..8 | — |

La placa antigua (F28335) controlaba **un** convertidor con un ISR a 20 kHz (`adc_SEQ2_isr`) que lo hacía todo: escalado ADC, RMS, PLL, máquina de estados, control (CTRL1/2/3, VSG, swing…) y modulación. La placa nueva duplica la carga de control, y el F28384D (dos C28x + CM) da para repartirla.

### 1.2 Arquitectura propuesta (resumen)

```mermaid
flowchart LR
    subgraph CPU1["CPU1 (C28x, 200 MHz, FPU64 + TMU) · maestro"]
        C1A[Arranque del sistema<br/>reloj, GPIO mux, X-BAR,<br/>propiedad de periféricos]
        C1B[ISR 20 kHz<br/>control del CONVERTIDOR 1]
        C1C[Protecciones HW comunes<br/>FSM del armario]
        CLA1[CLA1 opcional:<br/>escalado + protección SW rápida]
    end
    subgraph CPU2["CPU2 (C28x, 200 MHz, FPU64 + TMU)"]
        C2B[ISR 20 kHz<br/>control del CONVERTIDOR 2]
        C2C[Tareas lentas opcionales:<br/>RMS, potencias, logging]
    end
    subgraph CM["CM (Cortex-M4, 125 MHz)"]
        CMA[Ethernet EMAC + PHY KSZ8041]
        CMB[CAN-A DCAN: consignas/telemetría]
        CMC[Registro de eventos / servidor]
    end
    ADC[(ADC A/B/C/D<br/>propiedad CPU1)] --> C1B
    C1B -- "medidas conv.2<br/>MSGRAM + IPC" --> C2B
    C1B --> PWM1[ePWM1..4]
    C2B --> PWM2[ePWM5..8]
    CMPSS[(CMPSS + ADC PPB<br/>+ faults drivers)] --> XBAR[ePWM X-BAR] --> PWM1 & PWM2
    CM <-- "consignas / estado<br/>MSGRAM + IPC" --> CPU1
    CM <-- "consignas / estado" --> CPU2
```

| Núcleo | Rol | Periféricos propios |
|---|---|---|
| **CPU1** | Maestro del sistema + control del **convertidor 1** + protecciones comunes + FSM del armario | ADC A–D, CMPSS, ePWM1..4, X-BAR, GPIO conv. 1, SCIB/SCIC (RS-485), SPIA (flash de parámetros), DMA1, CLA1, CPU-Timers, watchdog externo |
| **CPU2** | Control del **convertidor 2** (misma librería de control, segunda instancia) | ePWM5..8, GPIO conv. 2 (Enable/Reset 5..8), CLA2 (opcional), DMA2 |
| **CM** | Comunicaciones: Ethernet y CAN | EMAC (MII, sólo disponible para el CM), DCAN-A (CANA). La SD no puede ir en el CM con el rutado actual (§4.9) |

**Principios de diseño**

1. **Un convertidor por CPU.** El código de control del F28335 está escrito para un convertidor; se reutiliza como *librería* (`ctrl_lib`) instanciada una vez en cada CPU, con su propio estado. Cada CPU dispone de todo su presupuesto (10 000 ciclos por periodo de 50 µs) para un convertidor, en vez de compartirlo entre dos.
2. **La parte crítica no depende de las comunicaciones.** El CM no tiene acceso a ePWM ni ADC: un bloqueo de la pila Ethernet/CAN nunca para el control. Las consignas llegan por memoria compartida con *timeout* (si caducan, la FSM pasa a un estado seguro).
3. **Protección por hardware.** Sobrecorriente/sobretensión y faults de driver disparan el *trip-zone* de las ePWM por X-BAR sin pasar por software (§4.5). El software (FSM) sólo gestiona estados y rearmes.
4. **Capa de placa (BSP) separada.** Todo lo que depende del rutado (pines, canales ADC, escalados, polaridades) vive en `board_*.h/.c`. Así el mismo firmware compila para la **placa del armario** y para el **controlCARD sobre la Typhoon HIL DSP 180** (§6), que tienen pines distintos.
5. **Calibraciones fuera del código.** Las ganancias/offsets que hoy son `#define` por `DEVICE` (BESS, EASY-RES, ALLT, Typhoon…) se guardan en la flash SPI externa de la placa (SST25VF040B) con CRC, y se cargan al arrancar.

### 1.3 Temporización

| Parámetro | Antiguo (F28335) | Propuesto (F28384D / F28388D) |
|---|---|---|
| SYSCLK | 150 MHz | 200 MHz |
| Reloj de ePWM | TBCLK = 75 MHz | EPWMCLK = SYSCLK/2 = 100 MHz, TBCLK = 100 MHz |
| Frecuencia de conmutación | 10 kHz (subida-bajada, TBPRD = 3750) | 10 kHz → **TBPRD = 5000** |
| Muestreo/control | 20 kHz (ePWM5 dedicado sólo a disparar el ADC) | 20 kHz, SOC en **CTR = 0 y CTR = PRD** de ePWM1 (ya no hace falta una ePWM sólo para disparar) |
| Actualización del ciclo de trabajo | DMA → CMPA, carga en CTR = 0 | Escritura directa de CMPA en el ISR, carga en **CTR = 0 o PRD** (doble actualización) |

Secuencia en cada periodo de muestreo (Ts = 50 µs):

```
t=0      ePWM1 CTR=0/PRD ─► SOC ADC A,B,C,D (en paralelo, ~6 turnos ≈ 2 µs)
~2 µs    ADCINT1 ─► ISR CPU1: copia medidas conv.2 a MSGRAM, IPC→CPU2
                    CPU1 controla conv.1      │  CPU2 (ISR IPC) controla conv.2
~20 µs   escribe CMPA ePWM1..4                │  escribe CMPA ePWM5..8
         (se cargan en el siguiente CTR=0/PRD: retardo de 1 muestra, como hasta ahora)
```

### 1.4 Estructura del proyecto (CCS, multinúcleo)

```
F2838x_hysgrid/
├── common/                      # compartido por los 3 núcleos
│   ├── ipc_map.h                # estructuras en MSGRAM, flags IPC, versión del protocolo
│   ├── board_cfg.h              # selección de placa: BOARD_ARMARIO / BOARD_TYPHOON_CC
│   └── units.h                  # tipos, constantes (Ts, f_sw, pu)
├── ctrl_lib/                    # C puro, sin registros: portado de dsp_hysgrid/src
│   ├── pll.c, park.c, svpwm.c
│   ├── ctrl1_cc.c, ctrl2_vc.c, ctrl3_pi_vsg.c, swing.c, statcom.c, ...
│   ├── rms_power.c, fsm_conv.c, ramps.c
│   └── ctrl_lib.h               # API: ctrl_init(ctx,cfg) / ctrl_step(ctx,meas,refs,out)
├── cpu1/                        # proyecto CCS CPU1 (arranca y libera CPU2 y CM)
│   ├── main_cpu1.c              # init sistema, arranque CPU2/CM, bucle de fondo
│   ├── board/                   # board_armario.c, board_typhoon.c (pinmux, canales, escalas)
│   ├── drv/                     # adc.c, epwm.c, protect.c (CMPSS/PPB/X-BAR/TZ), spi_flash.c, rs485.c
│   ├── isr_ctrl.c               # ISR 20 kHz conv.1
│   ├── fsm_cabinet.c            # FSM del armario (bus DC, precarga, ambos convertidores)
│   ├── cla/ (opcional)          # tareas CLA
│   └── 2838x_FLASH_lnk_cpu1.cmd
├── cpu2/
│   ├── main_cpu2.c, isr_ctrl.c  # ISR conv.2 (disparado por IPC)
│   └── 2838x_FLASH_lnk_cpu2.cmd
├── cm/
│   ├── main_cm.c                # planificador simple o FreeRTOS
│   ├── eth/ (lwIP: UDP telemetría / Modbus-TCP)
│   ├── can/ (protocolo de consignas actual)
│   └── log/ (oscilografía de fallos servida por Ethernet)
└── sysconfig/                   # .syscfg por núcleo (pinmux y periféricos con driverlib)
```

Se recomienda **C2000Ware + driverlib + SysConfig** en lugar de los ficheros de cabecera de registros (`DSP2833x_*`) del proyecto antiguo: el código queda legible y el pinmux lo valida SysConfig contra el encapsulado ZWT.

---

## 2. Mapa de E/S de la placa

Extraído de las hojas *Señales controlador e indicaciones*, *Entradas Analógicas Procesador*, *Conectores PWM*, *Drivers Motores*, *Comunicaciones Serie*, *Ethernet* y *JTAG y RESET*.

### 2.1 Ramas, drivers y PWM

Cada conector de driver (P3, P7, P10, P12, P4, P8, P11, P13) lleva **una rama**: dos PWM (superior/inferior), Fault y Reset. Hay un Enable por rama.

| Rama | Conector | PWM superior / inferior | ePWM | Reset (salida) | Fault (entrada) | Enable (salida) | Propuesta |
|---|---|---|---|---|---|---|---|
| 1 | P3  | PWM_T1 / T2   → GPIO0 / GPIO1   | ePWM1A/B | GPIO16 | GPIO17 | GPIO156 | Conv.1 fase a |
| 2 | P7  | PWM_T3 / T4   → GPIO2 / GPIO3   | ePWM2A/B | GPIO18 | GPIO19 | GPIO157 | Conv.1 fase b |
| 3 | P10 | PWM_T5 / T6   → GPIO4 / GPIO5   | ePWM3A/B | GPIO20 | GPIO21 | GPIO158 | Conv.1 fase c |
| 4 | P12 | PWM_T7 / T8   → GPIO6 / GPIO7   | ePWM4A/B | GPIO22 | GPIO23 | GPIO159 | Conv.1 neutro |
| 5 | P4  | PWM_T9 / T10  → GPIO8 / GPIO9   | ePWM5A/B | GPIO24 | GPIO25 | GPIO160 | Conv.2 fase a |
| 6 | P8  | PWM_T11 / T12 → GPIO10 / GPIO11 | ePWM6A/B | GPIO26 | GPIO27 | GPIO161 | Conv.2 fase b |
| 7 | P11 | PWM_T13 / T14 → GPIO12 / GPIO13 | ePWM7A/B | GPIO28 | GPIO29 | GPIO162 | Conv.2 fase c |
| 8 | P13 | PWM_T15 / T16 → GPIO14 / GPIO15 | ePWM8A/B | GPIO30 | GPIO31 | GPIO163 | Conv.2 neutro |

> La asignación rama → fase es una **propuesta**: hay que confirmarla con el cableado del armario. Lo importante es que las 4 ramas de un convertidor estén en ePWM consecutivas que posea la misma CPU.

Lógica hardware en la hoja *Drivers Motores* (relevante para el firmware):

- **Interbloqueo por hardware:** una NAND (74HCT2G00) por rama deshabilita el driver (MCP14A0304, pin ENA/ENB) si llegan a la vez PWM superior e inferior en alto. El tiempo muerto sigue siendo cosa de la ePWM.
- **Enable:** AND por diodos entre `ENABLE_PWMx` (activo a nivel alto) y la salida de la NAND, con *pull-up* a 5 V. GPIO a 0 → driver deshabilitado.
- **Fault:** optoacoplado (TLP388). Con fault, el opto conduce y lleva `dFault` a GND → **activo a nivel bajo** en el DSP (ideal para *trip-zone*).
- **Reset:** salida del DSP a través de un TLP388 hacia el driver (la polaridad efectiva depende del driver: hay que confirmarla).
- **Polaridad PWM:** activo en alto (igual que en el código antiguo, `DB_ACTV_HIC`).

### 2.2 Entradas analógicas

Referencias: cuatro **REF2930 (3,0 V) externas**, una por ADC (VREFHIA..D). Rango 0–3,0 V, la misma escala que el F28335: las constantes del código antiguo (`x·3/4096 − 1,5`) siguen valiendo si el acondicionamiento no ha cambiado.

| Señal | Pin ADC | Bola | Comparador asociado | Convertidor |
|---|---|---|---|---|
| IM_1 | ADCIN14 (común a los 4 ADC) | T4 | CMPIN4P | 1 |
| IM_2 | ADCIN15 (común a los 4 ADC) | U4 | CMPIN4N | 1 |
| IM_3 | ADCINA0 | U1 | — (DACOUTA) | 1 |
| IM_4 | ADCINA1 | T1 | — (DACOUTB) | 1 |
| IM_5 | ADCINA2 | U2 | CMPIN1P | 2 |
| IM_6 | ADCINA3 | T2 | CMPIN1N | 2 |
| IM_7 | ADCINA4 | U3 | CMPIN2P | 2 |
| IM_8 | ADCINA5 | T3 | CMPIN2N | 2 |
| MV_1 | ADCINB0 | V2 | — | 1 |
| MV_2 | ADCINB1 | W2 | — | 1 |
| MV_3 | ADCINB2 | V3 | CMPIN3P | 1 |
| MV_4 | ADCINB3 | W3 | CMPIN3N | 1 |
| MV_5 | ADCINB4 | V4 | — | 2 |
| MV_6 | ADCINB5 | W4 | — | 2 |
| MV_7 | ADCINC2 | R3 | CMPIN6P | 2 |
| MV_8 | ADCINC3 | P3 | CMPIN6N | 2 |
| VM_DC_1 | ADCINC4 | R4 | CMPIN5P | común |
| VM_DC_2 | ADCINC5 | P4 | CMPIN5N | común |
| IM_DC_1 | ADCIND0 | T5 | CMPIN7P | común |
| IM_DC_2 | ADCIND1 | U5 | CMPIN7N | común |
| IM_DC_3 | ADCIND2 | T6 | CMPIN8P | común |
| Sensor 1 | ADCIND3 | U6 | CMPIN8N | común (lento) |
| Sensor 2 | ADCIND4 | T7 | — | común (lento) |
| Sensor 3 | ADCIND5 | U7 | — | común (lento) |

Conectores: **P6** = MV_1..4 + ANA_IN_1..4 (convertidor 1), **P5** = MV_5..8 + ANA_IN_5..8 (convertidor 2), **P9** = medidas DC.

**Observación importante:** el ADC-A recibe **seis corrientes** (IM_3..IM_8), de ambos convertidores. Con un solo ADC esas seis se convierten en serie. En §4.4 se reparte para minimizar el desfase.

### 2.3 Comunicaciones y varios

| Función | Pines | Notas |
|---|---|---|
| CAN-A | GPIO36 (RX), GPIO37 (TX) | Mux 6 = CANA (DCAN); mux 10 = MCAN (CAN FD). Transceptor MAX33053E |
| RS-485 B | GPIO54 SCIB_TX, GPIO55 SCIB_RX (mux 6), GPIO51 #DE, GPIO52 RE, GPIO53 H/#F | MAX3079E (half/full duplex seleccionable con H/#F) |
| RS-485 C | GPIO38 SCIC_TX, GPIO39 SCIC_RX (mux 5), GPIO136 #DE, GPIO41 RE, GPIO40 H/#F | MAX3079E |
| Ethernet (MII, mux 14) | GPIO105 MDC, 106 MDIO, 108 INT, 109 CRS, 110 COL, 111 RX_CLK, 112 RX_DV, 113 RX_ER, 114–117 RXD0–3, 118 TX_EN, 120 TX_CLK, 121–124 TXD0–3 | PHY KSZ8041FTL (admite 100BASE-FX), RJ45 con transformador H1102. **GPIO119** (función mux: TX_ERR) se usa en la placa como **ENET_RST#**: configurarlo como GPIO de salida del CM |
| Puerto óptico | HFBR-1527Z / HFBR-2521 | En la misma hoja que `PWM_SYNCI`/`PWM_SYNCO`: parece la **sincronización de portadoras entre armarios** por fibra (confirmar) |
| Sincronismo PWM | GPIO35 = PWM_SYNCI, GPIO34 = PWM_SYNCO | Sustituye a GPIO32/33 (EPWMSYNCI/O) de la placa antigua |
| Flash SPI (parámetros) | GPIO57 STE (SPIA, mux 1), GPIO58 SIMO, GPIO59 SOMI, GPIO60 CLK (SPIA, mux 15) | SST25VF040B (4 Mbit). Los 4 pines son de SPIA (dos opciones de mux): válido |
| Micro SD | GPIO100 SD_CS, GPIO101 SD_SO, GPIO102 SD_DI, GPIO103 SD_CLK | ⚠️ **Rutado incompatible con SPIC** (mux 6: 100 = SIMO, 101 = SOMI, 102 = CLK, 103 = STE). Sólo coincide SOMI. Ver §4.9 y §7 |
| Entradas digitales | GPIO141..148 = DIG_IN_1..8 | Optoacopladas (TLP388), 15 V |
| LEDs | GPIO168 LED_1, 167 LED_2, 166 LED_3, 165 LED_4 | Por MOSFET FDV303N, activos en alto |
| Watchdog externo | GPIO83 WDI, GPIO82 WDO | |
| Arranque | GPIO84 = BOOT_0, GPIO72 = BOOT_1 (DIP S1, pull-ups) | 1/1 = Flash; 0/0 = Parallel IO; 0/1 = SCI; 1/0 = CAN (tabla de la hoja) |
| Reloj | Oscilador interno INTOSC2 (10 MHz) | El cristal X1 está mal rutado y no se usa (ver §9) |
| JTAG | Cabecera 2×10 (compatible 14/20 pines) | |

---

## 3. Reparto de núcleos

### 3.1 Alternativas consideradas

| Opción | Descripción | A favor | En contra |
|---|---|---|---|
| **A. Un convertidor por CPU** (recomendada) | CPU1 = conv.1 + sistema; CPU2 = conv.2; CM = comunicaciones | Reutiliza el código "1 DSP = 1 convertidor"; carga equilibrada; los fallos de un convertidor quedan aislados | Los ADC tienen un solo dueño → CPU1 pasa a CPU2 las medidas del conv.2 (≈ 0,3 µs) |
| B. Partición funcional | CPU1 = lazos internos de ambos convertidores; CPU2 = lazos externos (VSG, swing, droop, potencias, RMS) | Un único ISR rápido | CPU1 hace el doble de lazos rápidos; los lazos externos de CPU2 van con 1 muestra de retraso y hay que sincronizarlos con cuidado |
| C. Todo en CPU1 + CLA | CLA1 hace lazos de corriente; CPU1 el resto | Sin IPC | La CLA no admite `double` ni muchas funciones; aprovecha poco el segundo núcleo |

Con la opción A, la coordinación entre convertidores (bus DC común, reparto de potencia, arranque/parada conjunta) la lleva la **FSM del armario en CPU1**, que manda a CPU2 consignas y órdenes de habilitación por IPC.

### 3.2 CPU1: maestro + convertidor 1

**Arranque (una vez):**
1. `Device_init()`: PLL a 200 MHz desde el oscilador interno INTOSC2, flash con *wait-states*, copia de `ramfuncs` a RAM.
2. `Device_bootCPU2()` y `Device_bootCM()` (CPU1 es el único que puede arrancarlos).
3. Configuración global (sólo CPU1 puede):
   - **Pinmux de todos los GPIO** (`GPIO_setPinConfig`) y propiedad del registro de datos: `GPIO_setControllerCore()` → GPIO de Enable/Reset 5..8 a CPU2, Ethernet (incl. GPIO119 = ENET_RST#) y CAN al CM.
   - **Propiedad de periféricos** (`SysCtl_selectCPUForPeripheral`): ePWM5..8 → CPU2; el resto en CPU1. Asignación de DCAN-A al CM (§4.7). El EMAC ya es exclusivo del CM.
   - **Input X-BAR, ePWM X-BAR, Output X-BAR** (las tres las configura CPU1).
   - Reparto de RAM GSx entre CPU1/CPU2 (`MemCfg_setGSRAMControllerSel`).
4. ADC, CMPSS, ePWM1..4, protecciones, SPI flash (lectura de calibraciones), SCI.
5. Handshake IPC: espera a que CPU2 haya configurado ePWM5..8 → **pone `TBCLKSYNC = 1`** (bit global de CPU1: arranca todas las bases de tiempo a la vez).

**Ejecución:**

| Contexto | Frecuencia | Contenido |
|---|---|---|
| ISR ADCINT1 (prioridad máxima) | 20 kHz | 1) copiar medidas brutas del conv.2 a MSGRAM y lanzar IPC → CPU2; 2) escalar conv.1 + DC; 3) `ctrl_step(conv1)`; 4) escribir CMPA de ePWM1..4; 5) protección SW de respaldo |
| ISR CPU-Timer0 | 1 kHz | FSM del armario, rampas, filtros lentos, sensores (Sensor 1..3), entradas digitales, LEDs, watchdog externo |
| Bucle de fondo | — | RS-485 (si se usa), escritura de parámetros en la flash SPI, diagnóstico |
| ISR TZ (sólo aviso) | asíncrona | Registra qué disparó el *trip* (latch de X-BAR) y fuerza la FSM a FAULT; el apagado ya lo hizo el hardware |

### 3.3 CPU2: convertidor 2

- Configura **ePWM5..8** (por ser su dueño) y su *trip-zone*, y GPIO de Enable/Reset 5..8.
- ISR por **IPC flag** que pone CPU1 cuando las medidas están en MSGRAM. Ejecuta la misma `ctrl_step()` que CPU1 con el contexto del convertidor 2 y escribe CMPA de ePWM5..8.
- Devuelve a CPU1 por MSGRAM CPU2→CPU1: estado de su FSM, potencias, magnitudes para telemetría.
- Si no le llegan medidas nuevas en un periodo (contador de secuencia congelado) → deshabilita sus ramas.

### 3.4 CLA1 / CLA2 (opcional, fase 2)

No hacen falta en la primera versión: con 200 MHz y TMU, cada CPU tiene margen para un convertidor. Si luego falta tiempo, lo natural es pasar a la CLA de cada CPU el **escalado de medidas + comprobación de límites + lazo de corriente**. Requisitos: código en `float` (la CLA no admite `double`) y sin llamadas a librería.

### 3.5 CM (Cortex-M4): comunicaciones

- **Ethernet**: EMAC del CM (es un periférico exclusivo del CM) + PHY KSZ8041 por MII. Pila lwIP (C2000Ware tiene ejemplos para el CM): telemetría UDP de alta tasa y/o Modbus-TCP para el SCADA.
- **CAN**: DCAN-A asignado al CM (en el F2838x D los DCAN se pueden asignar a CPU1, CPU2 o CM). Protocolo actual de consignas (`eCAN_RW`, IDs por equipo) migrado, con el ID base configurable desde la flash de parámetros en vez de `DEVICE`. Si más adelante interesa CAN FD, el MCAN sale por los mismos pines (mux 10) y también puede ir al CM.
- **Registro**: oscilografía de fallos en GSx RAM servida por Ethernet. La SD no es viable con el rutado actual (§4.9).
- Sin acceso a ePWM/ADC: si el CM se cuelga, el control sigue y las consignas caducan por *timeout*.

### 3.6 Comunicación entre núcleos (IPC)

| Zona | Tamaño | Escribe | Lee | Contenido |
|---|---|---|---|---|
| MSGRAM CPU1→CPU2 | 2 KB | CPU1 | CPU2 | Medidas brutas conv.2 (cada 50 µs) + consignas/órdenes FSM (1 kHz) |
| MSGRAM CPU2→CPU1 | 2 KB | CPU2 | CPU1 | Estado conv.2, potencias, flags |
| MSGRAM CPU1↔CM / CPU2↔CM | 2 KB c/u | — | — | Consignas desde CAN/Ethernet; telemetría hacia el CM |
| GSx RAM | según `MemCfg` | dueño | — | Búferes de oscilografía para el CM (opcional) |

Reglas:
- Estructuras declaradas una sola vez en `common/ipc_map.h`, con `#pragma DATA_SECTION` y versión de protocolo.
- Las estructuras grandes se publican con **contador de secuencia** (o doble búfer con índice) para que el lector no lea medio actualizado.
- Cuidado con la **diferencia de tamaños entre C28x y Cortex-M4**: en C28x `char` = 16 bits y la unidad mínima direccionable es 16 bits. En las estructuras compartidas con el CM, usar sólo `uint16_t`/`uint32_t`/`float` con alineación explícita (C2000Ware lo documenta en sus ejemplos IPC C28x↔CM).
- Flags IPC: `IPC_FLAG0` = medidas conv.2 listas (CPU1→CPU2, con interrupción); `IPC_FLAG1` = consignas nuevas; flags del CM para comandos asíncronos.

---

## 4. Configuración de periféricos

### 4.1 Reloj, memoria y sistema

| Elemento | Configuración |
|---|---|
| PLL | SYSCLK = 200 MHz (CPU1/CPU2), CM = 125 MHz. Fuente: INTOSC2 de 10 MHz (el cristal X1 no se usa). |
| EPWMCLK | SYSCLK/2 = 100 MHz (valor por defecto del divisor) |
| Flash | *Wait-states* según la tabla del datasheet para 200 MHz; código crítico (ISR, `ctrl_step`) en RAM (`.TI.ramfunc`) |
| RAM | LSx de CPU1/CPU2 para datos del control (también accesibles por su CLA); GSx para búferes compartidos |
| Coma flotante | Compilar con `--float_support=fpu64 --tmu_support=tmu0 --fp_mode=relaxed`. Usar **`float`** en el control (ver §5.2) |
| Watchdog interno | Activo en CPU1 y CPU2, servido desde el ISR de 1 kHz |
| Watchdog externo | Conmutar GPIO83 (WDI) desde el ISR de 1 kHz de CPU1; leer WDO (GPIO82) para diagnóstico |
| NMI / ERRORSTS | Rutina NMI que fuerza el apagado de las PWM (por si hay error de RAM/flash/reloj) |

### 4.2 GPIO y propiedad

- **Todo el pinmux lo hace CPU1** (SysConfig genera `Board_init()` para CPU1).
- **Propiedad de los registros de datos** (`GPxCSEL`): conv.1 (GPIO16..23, 156..159) → CPU1; conv.2 (GPIO24..31, 160..163) → CPU2; Ethernet y CAN → CM.
- Entradas de **Fault** (GPIO17..31 impares): entrada, sin pull-up interno (la placa ya lo tiene), **cualificación por 6 muestras** con un periodo de ≈ 100–200 ns para filtrar ruido de conmutación sin retrasar mucho el *trip* (ajustar según el ruido real).
- **Enable** (GPIO156..163): salida, valor inicial 0 (driver deshabilitado), activo en alto. Escribir el 0 en el latch **antes** de configurar el pin como salida.
- **Reset de drivers** (GPIO16..30 pares): salida; pulso de rearme generado por la FSM (polaridad por confirmar).
- Pines **ePWM**: hasta que las ePWM estén configuradas y el *trip* forzado, dejarlos como GPIO de salida a 0; luego pasarlos a función EPWMxA/B.

### 4.3 ePWM (8 ramas)

**Base de tiempo** (igual para las 8):

```c
#define F_SW_HZ        10000.0f
#define TBCLK_HZ       100e6f
#define EPWM_TBPRD     (uint16_t)(TBCLK_HZ / (2.0f * F_SW_HZ))   // 5000, subida-bajada
#define DEADTIME_NS    1000u                                    // definir en ns, no en cuentas
#define EPWM_DB_CNT    (uint16_t)(DEADTIME_NS * 1e-9f * TBCLK_HZ) // 100 cuentas
```

| Bloque | Configuración |
|---|---|
| TB | Subida-bajada, HSPCLKDIV = CLKDIV = /1, PRD con *shadow* |
| Sincronismo | **ePWM1 maestra**: SYNCOUT en CTR = 0. ePWM2..8 esclavas con `PHSEN = 1`, fase 0, origen de sincronismo = SYNCOUT de ePWM1 (en F2838x cada ePWM elige su origen con `EPWM_setSyncInPulseSource`). Para sincronismo externo (antiguo `EXT_SYNC = 1`): GPIO35 → INPUTXBAR5/6 → `EXTSYNCIN` y ePWM1 también esclava. La salida `PWM_SYNCO` (GPIO34) por OUTPUTXBAR o como EXTSYNCOUT |
| CC | CMPA con *shadow*, carga en **CTR = 0 o PRD** (control a 20 kHz = doble actualización). Si se quiere mantener exactamente el comportamiento antiguo: sólo CTR = 0 |
| AQ | Igual que antes: A: CAU → 0, CAD → 1; la salida B se genera con la banda muerta |
| DB | `OUT_MODE = FULL`, `POLSEL = ACTIVE_HIGH_COMPLEMENTARY`, `IN_MODE = A para ambos`, RED = FED = `EPWM_DB_CNT` |
| TZ | Ver §4.5. Acción: A y B **forzadas a 0** (`TZA = TZB = LOW`), *one-shot* |
| ET (sólo ePWM1) | SOCA en `CTR = 0 o PRD` → dispara los 4 ADC. ePWM5 deja de usarse como temporizador del ADC |
| Propiedad | ePWM1..4 → CPU1, ePWM5..8 → CPU2. El sincronismo es por hardware y funciona entre ePWM de CPUs distintas |
| Arranque | CPU1: `TBCLKSYNC = 0` → configura ePWM1..4 → espera IPC "ePWM5..8 listas" de CPU2 → `TBCLKSYNC = 1` |

**Modulación de 4 ramas:** se mantiene la modulación por portadora con rama de neutro (`eta_n`) del código actual. La SVPWM 3D para 4 ramas iría en `ctrl_lib/svpwm.c`, independiente del hardware.

**Escritura de los ciclos de trabajo:** el DMA del código antiguo (necesario en el F28335 por el remapeo de ePWM al *Peripheral Frame 3*) **ya no hace falta**: la CPU escribe CMPA de 4 ePWM en unos pocos ciclos. Usar escritura directa (`EPWM_setCounterCompareValue`, o mejor el registro directamente en el ISR) con saturación previa a [0, TBPRD].

### 4.4 ADC

**Modo:** 12 bits, *single-ended* (todas las entradas de la placa son asimétricas), referencia **externa** de 3,0 V (REF2930 en VREFHI A..D). El F2838x admite también 16 bits *single-ended* (24 entradas, 1,1 MSPS frente a 3,5 MSPS en 12 bits). Con seis turnos por ráfaga, 16 bits triplicaría el desfase entre corrientes del ADC-A, así que se recomienda 12 bits para las medidas de control y, si acaso, 16 bits sólo para medidas lentas. ADCCLK = SYSCLK/4 = 50 MHz. Cargar las calibraciones de fábrica (`ADC_setMode` / `Device_init` ya lo hace con driverlib).

**Disparo:** ePWM1 SOCA (CTR = 0 o PRD) dispara a la vez los 4 ADC. Los 4 convierten **en paralelo**: el desfase entre medidas lo marca la columna (turno) en que queda cada una.

Asignación de SOC propuesta (cada fila es un turno, ≈ 0,3 µs con ACQPS ≈ 75–100 ns + 10,5 ciclos de conversión):

| Turno | ADC-A | ADC-B | ADC-C | ADC-D |
|---|---|---|---|---|
| SOC0 | IM_3 (A0) — conv.1 | MV_1 (B0) — conv.1 | **IM_1 (canal 14)** — conv.1 | **IM_2 (canal 15)** — conv.1 |
| SOC1 | IM_4 (A1) — conv.1 | MV_2 (B1) — conv.1 | VM_DC_1 (C4) | IM_DC_1 (D0) |
| SOC2 | IM_5 (A2) — conv.2 | MV_3 (B2) — conv.1 | VM_DC_2 (C5) | IM_DC_2 (D1) |
| SOC3 | IM_6 (A3) — conv.2 | MV_4 (B3) — conv.1 | MV_7 (C2) — conv.2 | IM_DC_3 (D2) |
| SOC4 | IM_7 (A4) — conv.2 | MV_5 (B4) — conv.2 | MV_8 (C3) — conv.2 | — |
| SOC5 | IM_8 (A5) — conv.2 | MV_6 (B5) — conv.2 | — | — |
| SOC lentas (baja prioridad, CPU-Timer 1 kHz) | — | — | — | Sensor 1..3 (D3..D5) |

- Las corrientes del conv.1 quedan en los turnos 0–1 (IM_1, IM_2 e IM_3 simultáneas). Las del conv.2 quedan repartidas en los turnos 2–5 del ADC-A: unos **1,2 µs de desfase** entre la primera y la última. Respecto al periodo de 100 µs de conmutación es pequeño, pero si se nota se puede compensar o cambiar de orden. La solución definitiva es de hardware (§7): repartir cada fase de un mismo convertidor en ADC distintos.
- ADCIN14/15 están unidos a los 4 ADC: cada uno se muestrea **en un solo ADC** (14 en C, 15 en D), nunca en dos a la vez.
- **ADCINT1** de ADC-A (el que más turnos tiene, termina el último) al acabar SOC5 → ISR de control de CPU1. Las SOC lentas con prioridad *round-robin* por debajo de las de control (`ADC_setSOCPriority`), para que nunca retrasen la ráfaga de 20 kHz.
- **Post-Processing Blocks (PPB):** 4 por ADC. Sirven para quitar el offset por hardware y, sobre todo, como **comparadores digitales de límite** cuya salida (ADCxEVTy) puede disparar el *trip-zone* (§4.5).
- Escalado: tabla en la BSP `{canal, ganancia, offset}` cargada desde la flash de parámetros. El código de control recibe magnitudes físicas (A, V) en `float`.

### 4.5 Protecciones por hardware (CMPSS + PPB + faults → X-BAR → TZ)

Objetivo: cualquier sobrecorriente o fault de driver apaga las ramas en < 1 µs sin depender del software.

Cobertura según el rutado:

| Señal | Comparador analógico (CMPSS) | Límite digital ADC (PPB) | Elección |
|---|---|---|---|
| IM_1 | CMPSS4 (CMPIN4P) | ADC-C PPB | **CMPSS4** (más rápido) |
| IM_2 | sólo como CMPIN4N (no sirve como entrada positiva) | ADC-D PPB1 | **PPB** |
| IM_3, IM_4 | no (pines DACOUT) | ADC-A PPB1, PPB2 | **PPB** |
| IM_5 | CMPSS1 (CMPIN1P) | — | **CMPSS1** |
| IM_6 | sólo CMPIN1N | ADC-A PPB3 | **PPB** |
| IM_7 | CMPSS2 (CMPIN2P) | — | **CMPSS2** |
| IM_8 | sólo CMPIN2N | ADC-A PPB4 | **PPB** |
| VM_DC_1 | CMPSS5 (CMPIN5P) | — | **CMPSS5** (sobretensión de bus) |
| VM_DC_2 | sólo CMPIN5N | ADC-C PPB | **PPB** |
| IM_DC_1 | CMPSS7 (CMPIN7P) | — | **CMPSS7** |
| IM_DC_3 | CMPSS8 (CMPIN8P) | — | **CMPSS8** |
| IM_DC_2 | sólo CMPIN7N | ADC-D PPB2 | **PPB** |

> En el F2838x la entrada positiva de los dos comparadores de cada CMPSS es siempre CMPINxP; CMPINxN sólo puede ser la negativa (en vez del DAC interno). Por eso las señales en pines "N" se protegen con PPB. Confirmarlo en el TRM (capítulo CMPSS) antes de cerrar el diseño.

Para corrientes bipolares (offset en 1,5 V): COMPH con DAC = umbral positivo y COMPL con DAC = umbral negativo; ambos al **filtro digital** (cuenta de muestras) → `CTRIPH/CTRIPL`. Los PPB se configuran con `TRIPHI`/`TRIPLO` simétricos alrededor del offset.

**Encaminamiento (ePWM X-BAR, configurado por CPU1):**

| TRIP | Fuentes (OR) | Destino |
|---|---|---|
| TRIP4 | Faults ramas 1–4 (GPIO17/19/21/23 → INPUTXBAR) + CMPSS4 + PPB IM_2/IM_3/IM_4 | ePWM1..4 (conv.1) |
| TRIP5 | Faults ramas 5–8 (GPIO25/27/29/31 → INPUTXBAR) + CMPSS1/2 + PPB IM_6/IM_8 | ePWM5..8 (conv.2) |
| TRIP7 | CMPSS5 (V_DC alta) + PPB VM_DC_2 + CMPSS7/8 + PPB IM_DC_2 + parada de emergencia (DIG_IN si procede) | **las 8 ePWM** |

En cada ePWM: TRIPx → *Digital Compare* (DCAEVT1/DCBEVT1) → **one-shot trip** → A = B = 0. Además el ISR de TZ (o la FSM) pone a 0 los ENABLE de las ramas afectadas: doble barrera.

- Las 8 entradas de fault ocupan 8 de las 16 entradas del Input X-BAR; quedan libres para SYNCI y otras.
- El *latch* de flags de la ePWM X-BAR (`XBAR_getInputFlagStatus`) permite saber **qué** disparó: se guarda en el registro de eventos.
- El rearme (*clear* del one-shot) sólo lo hace la FSM, tras pulso de Reset a los drivers y comprobación de que las causas han desaparecido.
- Se mantiene la **protección por software** del código antiguo (`state_mach`: límites de V_h, corrientes de pico, RMS, frecuencia) como segunda capa en el ISR.

### 4.6 DMA

Ya no hace falta para el control (ver §4.3). Usos opcionales:
- Copiar a GSx RAM un búfer circular de medidas (oscilografía) que el CM envía por Ethernet tras un fallo, sin coste de CPU.
- Copiar las medidas del conv.2 a MSGRAM CPU1→CPU2 (el DMA de CPU1 tiene acceso de escritura a esa MSGRAM; confirmar en la tabla de accesos del TRM). En principio basta con copiarlas por software: son 10 palabras.

### 4.7 CAN

- Placa: CAN-A en **GPIO36/37** (mux 6 = DCAN CANA), transceptor MAX33053E.
- Recomendación: **DCAN-A asignado al CM** (la asignación la hace CPU1 con la API de SysCtl para periféricos compartidos con el CM; ver el ejemplo de CAN del CM en C2000Ware). Es igual en F28388D y F28384D. Mantener el protocolo actual (mensajes de 8 bytes, IDs base + 4·equipo) con el ID base configurable.
- Arranque por CAN: el *boot* CAN (GPIO72 = 1, GPIO84 = 0) usa siempre CANA, y estos pines son de CANA. Con las opciones de *boot* por defecto, comprobar en el TRM que los GPIO de CANA para el *bootloader* son 36/37 (o reconfigurarlos en OTP).
- Las consignas recibidas (`struct CAN_read`) se publican en MSGRAM CM→CPU1 con marca de tiempo. CPU1 aplica *timeout* (p. ej. 500 ms sin consignas → rampa a P = Q = 0 o parada, según el modo).

### 4.8 RS-485 (SCIB, SCIC)

- SCIB en GPIO54/55, SCIC en GPIO38/39, con control de dirección por GPIO (#DE, RE) y modo dúplex (H/#F).
- Si se usan para Modbus-RTU u otro protocolo lento: en **CPU1**, con FIFO e interrupción (el CM no tiene SCI; tiene UART en otros pines).
- Al arrancar: #DE en reposo (recepción), H/#F según el cableado del bus.

### 4.9 SPI: flash de parámetros y micro SD

- **Flash SST25VF040B en SPIA** desde CPU1: GPIO58 SIMO, GPIO59 SOMI y GPIO60 CLK con mux 15; GPIO57 STE con mux 1. Es todo SPIA, así que funciona. Aun así, se recomienda **STE como GPIO** controlado por software: la SST25 necesita CS bajo durante toda la transacción (comando + dirección + datos), y la STE por hardware se libera entre palabras si no se fuerza. Modo maestro a ≈ 10 MHz. Contenido: calibraciones por canal, ID CAN, parámetros de control y contador de fallos, con CRC y dos copias (A/B).
- **Micro SD (GPIO100..103): el rutado no encaja con ningún SPI.** Estos pines son SPIC (mux 6, periférico C28x, no del CM) con 100 = SIMO, 101 = SOMI, 102 = CLK y 103 = STE. La placa los usa como 100 = CS, 101 = SO (bien), 102 = DI y 103 = CLK. Opciones:
  1. **Recablear en la próxima revisión**: SD_DI → GPIO100, SD_CLK → GPIO102, SD_CS → GPIO103 (o CS en cualquier GPIO).
  2. Con la placa actual: SPI por *bit-banging* desde CPU1 en el bucle de fondo (lento, sólo para logs esporádicos), o puentes en la placa.

### 4.10 Entradas digitales y LEDs

- DIG_IN_1..8 (GPIO141..148): leídas a 1 kHz con *debounce* software. Si alguna es una **seta de emergencia o señal de interruptor**, llevarla además por Input X-BAR a TRIP7.
- LEDs: LED_1 = *heartbeat* CPU1, LED_2 = *heartbeat* CPU2 (a través de flag IPC), LED_3 = estado FSM, LED_4 = fallo.

### 4.11 Sincronismo y fibra óptica

- `PWM_SYNCI` (GPIO35) y `PWM_SYNCO` (GPIO34) llegan a la hoja del puerto óptico (HFBR): permiten sincronizar portadoras entre armarios, como el antiguo `EXT_SYNC`.
- GPIO34/35 no tienen función directa de SYNCOUT/SYNCIN (la única EXTSYNCOUT directa está en GPIO6, que aquí es PWM). Por eso hay que pasar por las X-BAR:
- Maestro: ePWM1 SYNCOUT → EXTSYNCOUT → **OUTPUTXBAR1** → GPIO34 (mux 1).
- Esclavo: GPIO35 → **INPUTXBAR5** → EXTSYNCIN1 → ePWM1 (y ésta propaga al resto).
- No seleccionar en GPIO34/35 las funciones `ESC_SYNC`/`ESC_LATCH`: sólo existen en el F28388D del Typhoon, no en el F28384D de la placa.
- Selección maestro/esclavo **por parámetro** (flash) en vez de `#define`.

---

## 5. Migración del código antiguo

### 5.1 Correspondencia de ficheros

| Antiguo (`dsp_hysgrid/src`) | Nuevo | Cambio |
|---|---|---|
| `main.c` (ISR monolítico con `#if CTRL == …`) | `cpu1/isr_ctrl.c`, `cpu2/isr_ctrl.c` + `ctrl_lib/ctrl_select.c` | El ISR sólo hace E/S; el control se llama por puntero a función o `switch` sobre un modo **configurable en tiempo de ejecución** (con PWM paradas) |
| `ADC_configuration.c` | `cpu1/drv/adc.c` + `board_*.c` | Tabla de canales por placa; escalado con calibración de flash |
| `ePWM_configuration.c`, `DMA_configuration.c` | `cpu1/drv/epwm.c` (+ equivalente en CPU2) | Sin DMA; sincronismo por `EPWM_setSyncInPulseSource` |
| `GPIO_configuration.c` (`enable_ePWM`, `reset_drivers`) | `board_*.c` (`bsp_enable_leg()`, `bsp_reset_driver()`) | Un enable por rama, 8 ramas |
| `State_machine.c` | `ctrl_lib/fsm_conv.c` (por convertidor) + `cpu1/fsm_cabinet.c` | La FSM del armario coordina ambos convertidores y el bus DC |
| `eCAN_Configuration.c` | `cm/can/` | eCAN (F28335) → CAN del CM; mailboxes → objetos de mensaje |
| `CTRL1*.c`, `CTRL2*.c`, `CTRL3*.c`, `swing.c`, `STATCOM.c`, `AHF.c`, `PLL_Park_transformations.c`, `calculations.c`, `external_loops.c` | `ctrl_lib/` | Portados casi tal cual (ver §5.2) |
| `type_structs.h` (`DEVICE`, ganancias/offsets) | `board_cfg.h` + flash de parámetros | Se acaba con el `#if DEVICE == …` |
| `DSP2833x_*.c/.asm`, `F28335.cmd` | C2000Ware F2838x (device, driverlib) + `.cmd` por núcleo | Sustitución completa |

### 5.2 Puntos de atención al portar

1. **`double` cambia de tamaño.** En el F28335 (COFF) `double` era de 32 bits. En el F2838x con **EABI** (obligatorio para el CM, recomendado en C28x) **`double` es de 64 bits**. La FPU64 lo calcula en hardware, pero más despacio que `float`, y la TMU sólo acelera `float`. Hay que cambiar `double` por `float` en todo `ctrl_lib` y añadir sufijo `f` a las constantes (`0.866025403784439` → `0.8660254f`). Si no, el ISR puede tardar varias veces más.
2. **Trigonometría con TMU:** `__sinpuf32`, `__cospuf32`, `__atan2puf32`, `__sqrt`, o `sinf`/`cosf` con `--tmu_support=tmu0 --fp_mode=relaxed`. Es especialmente útil en PLL, Park/Clarke y VSG.
3. **Paso de estructuras por valor:** muchas funciones devuelven `struct` grandes (`struct ADC_conv`, `struct PLL_output`, `struct duty_cycle`). Pasarlas por puntero a un contexto por convertidor (`ctrl_ctx_t *ctx`). Así se ahorran copias y el mismo código sirve a CPU1 y CPU2.
4. **Variables `static` dentro de funciones** (integradores PI, filtros, `Fault_Type_in`…): moverlas al contexto. Si no, en la opción A no hay problema (cada CPU tiene su copia), pero impediría ejecutar dos convertidores en el mismo núcleo y complica reinicializar.
5. **El planificador `T_SCH`** (RMS y potencias repartidos en 10 ranuras) puede ir a la tarea de 1 kHz o quedarse en el ISR si hay margen.
6. **Escalados:** con referencia de 3,0 V y 12 bits la LSB es idéntica (3/4096). Comprobar el acondicionamiento (hojas 1–6: LM833, divisores) para recalcular las ganancias de cada canal.
7. **Valores de banda muerta:** `EPWM_MIN_DB = 25` con TBCLK = 75 MHz equivalía a 333 ns (el comentario dice 1 µs). Definirlo en ns (§4.3) para evitar errores al cambiar de reloj.

---

## 6. Configuraciones del F28388D (Typhoon) que no valen en el F28384D (placa)

Se depura en el controlCARD **TMDSCNCD28388D (F28388D)** sobre la Typhoon HIL DSP 180, y el firmware final corre en la placa del armario con un **F28384D**. El riesgo es que algo funcione en el banco y falle en la placa. Hay dos fuentes de incompatibilidad:
- **Silicio:** lo que tiene el F28388D y no tiene el F28384D. Si se usa en el banco, no estará en la placa.
- **Plataforma:** el controlCARD sobre la HIL DSP 180 tiene otro rutado que la placa.

### 6.1 Diferencias de silicio F28388D frente a F28384D

Fuente: datasheet **SPRSP14E** (TMS320F2838x, rev. junio 2023), Tabla 5-1 *Device Comparison*, Tabla 6-7 *GPIO Muxed Pins* y Tabla 8-10 (PARTIDH). Un mismo datasheet cubre F28388D/S, F28386D/S y F28384D/S.

**Funcionalmente, sólo cambian dos bloques:**

| Recurso | F28388D | F28384D | Impacto en este proyecto |
|---|---|---|---|
| **EtherCAT Slave Controller (ESC)** | 1 (asignable a CPU1 o CM) | **No** | **Prohibido en el firmware.** En el Typhoon funcionaría, pero la placa no lo tiene: ni el ESC, ni su RAM, ni las funciones de mux `ESC_*` (GPI/GPO, LATCH, SYNC, LEDs, MII), ni el ESC como destino del Input X-BAR. Atención: SysConfig ofrece funciones `ESC_*` en pines que la placa usa (GPIO34/35 de sincronismo, GPIO100–103 y GPIO108–124 del MII) |
| **CLB (Configurable Logic Block)** | 8 *tiles* | **No** | **Prohibido en el firmware.** En el Typhoon funcionaría, pero en la placa no hay CLB. Por tanto, nada de lógica propia en CLB (interbloqueos, enclavamientos de protección, PWM especiales), ni ejemplos de C2000Ware basados en CLB, ni salidas `CLB_OUTPUTXBARx`. Todo lo de §4.5 se hace con CMPSS, PPB, X-BAR y TZ, que sí tiene el F28384D |
| Identificador de dispositivo (PARTIDH) | 0x03FF0300 | 0x03FB0300 | Un `.ccxml` por banco (F28388D en el Typhoon, F28384D en la placa). No escribir código que compruebe el PARTIDH. C2000Ware es el mismo (`f2838x`) para ambos |
| Grados de temperatura | S (−40 a 125 °C TJ) | S y variante -Q1 (AEC-Q100) | Sin impacto |

**Idéntico en ambos** (por eso el resto del firmware se prueba igual): 2× C28x a 200 MHz con FPU32/64, TMU y VCRC; 2 CLA tipo 2; flash C28x de 1 MB (512 KB por CPU) y la misma RAM; CM Cortex-M4 a 125 MHz con 512 KB de flash; 4 ADC de 12/16 bits; 8 CMPSS; 16 ePWM (HRPWM en ePWM1–8); 7 eCAP; 3 eQEP; 8 canales SDFM; FSI; 4 SCI; 4 SPI; 2 I2C; 2 McBSP; 2 DCAN (asignables a CPU1, CPU2 o CM); 1 MCAN (CPU1 o CM); EMAC, SSI, UART e I2C del CM; USB; DMA; IPC; X-BAR; DCSM/AES. **El encapsulado ZWT y la tabla de mux de los GPIO son los mismos** para todos los F2838x.

Conclusión: si no se usan EtherCAT ni CLB, **un mismo binario se comporta igual en los dos chips** (salvo las diferencias de plataforma de §6.2). La CPU, la memoria y todos los periféricos que propone este documento son idénticos.

Reglas prácticas para que lo validado en el Typhoon sirva en la placa:
- **Desarrollar pensando en el F28384D** también en la compilación del Typhoon. Si SysConfig deja elegir la variante F28384D (comprobarlo en la versión instalada), seleccionarla en ambos bancos para que ni siquiera ofrezca ESC ni CLB. Si no, definir `HAS_ESC = 0` y `HAS_CLB = 0` en `board_cfg.h` y revisarlo en cada cambio de `.syscfg`. El F28388D ejecuta sin problemas el código pensado para el F28384D; al revés no.
- No usar ejemplos de C2000Ware de EtherCAT o CLB como base de ningún módulo.
- Las funciones de mux `ESC_*` y `CLB_OUTPUTXBARx` no deben aparecer en ningún `.syscfg`. El datasheet no aclara qué hacen en un dispositivo que no tiene ESC/CLB: tratarlas como no funcionales.
- Si algún día se quiere EtherCAT o CLB, haría falta cambiar el DSP de la placa por un F28388D (EtherCAT + CLB) o un F28386D (sólo CLB). Tienen el mismo encapsulado y la misma asignación de pines, así que la placa valdría sin cambios.

### 6.2 Diferencias de plataforma: placa del armario frente a HIL DSP 180

Según el manual de Typhoon (HIL DSP 180 Interface → *Detailed description*):

**Analógicas: compatibles.** Las 24 salidas analógicas de la HIL llegan exactamente a los mismos 24 pines ADC que usa la placa (A0–A5, 14, 15, B0–B5, C2–C5, D0–D5). La tabla de SOC de §4.4 vale tal cual. Sólo cambian los **escalados** (rango de las AO de la HIL frente al acondicionamiento de la placa) y la **referencia** del ADC del controlCARD, que hay que comprobar en su esquemático. Asignación propuesta en el modelo de Typhoon:

| HIL AO | Pin DSP | Señal de la placa |
|---|---|---|
| AO1..AO6 | A0..A5 | IM_3..IM_8 |
| AO7, AO8 | ADCIN14, ADCIN15 | IM_1, IM_2 |
| AO9..AO14 | B0..B5 | MV_1..MV_6 |
| AO17..AO20 | C2..C5 | MV_7, MV_8, VM_DC_1, VM_DC_2 |
| AO15, AO16, AO21 | D0, D1, D2 | IM_DC_1, IM_DC_2, IM_DC_3 |
| AO22..AO24 | D3..D5 | Sensor 1..3 |

**PWM: compatibles.** GPIO0..15 (ePWM1A..8B) van a las DI1..DI16 de la HIL.

**El resto NO coincide:**

| Función | Placa del armario | Interfaz HIL DSP 180 | Consecuencia en la compilación Typhoon |
|---|---|---|---|
| Faults de drivers | GPIO17..31 (impares) | No enrutados. Las salidas digitales de la HIL (DO) llegan a GPIO54–57, 50–53, 35–38, 60–63 | En la BSP Typhoon, faults → p. ej. GPIO50–53 y 60–63 (DO5–8, DO13–16). El Input X-BAR admite cualquier GPIO, así que sólo cambia el número de GPIO de cada INPUTXBAR |
| Enables | GPIO156..163 | No enrutados. Entradas digitales de la HIL (DI17–24) en GPIO34, 39, 40, 41, 44, 45, 48, 49 | Enables de la BSP Typhoon en p. ej. GPIO39/40/41/44 (o uno por convertidor) |
| Resets de drivers | GPIO16..30 (pares) | No enrutados | Simular por DI libres o ignorar |
| CAN-A | GPIO36/37 | GPIO30/31 (transceptor SN65HVD232 + RJ45) | Pinmux de CAN distinto; además GPIO36/37 son DO de la HIL |
| RS-485 (SCIB/SCIC) | GPIO54/55, 38/39 + control 40/41/51–53/136 | GPIO54/55/38 son DO de la HIL; 39–41 son DI | **No configurar estos pines como salidas en la compilación Typhoon:** habría conflicto eléctrico con las salidas de la HIL |
| Flash SPI | GPIO57–60 | GPIO57, 60 son DO de la HIL | Desactivar en Typhoon; calibraciones por defecto compiladas (todo 1/0) |
| SYNCI / SYNCO | GPIO35 / GPIO34 | GPIO35 = DO9, GPIO34 = DI17 | Coinciden en sentido: se puede probar el sincronismo externo desde la HIL |
| Ethernet, SD, LEDs, entradas digitales, watchdog externo | Ver §2.3 | El controlCARD tiene su propio PHY/USB/LEDs con otro pinmux | Probar sólo con la placa real o con la BSP del controlCARD |
| Reloj | INTOSC2 | INTOSC2 | Ninguna: la misma configuración |
| Arranque | DIP S1 (GPIO72/84) | Interruptores del controlCARD | — |

**Recomendación:** dos BSP seleccionadas con un símbolo del proyecto (`BOARD_ARMARIO` / `BOARD_TYPHOON_CC`), con dos ficheros `.syscfg` (o una sola configuración SysConfig con dos `board_*.c`). La lógica de control, las FSM, la IPC y la configuración de ADC/ePWM/CMPSS son **idénticas** en ambas; sólo cambian pines, escalados y la presencia de periféricos de comunicación.

---

## 7. Puntos del hardware a verificar

| # | Punto | Por qué importa |
|---|---|---|
| 1 | **Estado de ENABLE y PWM durante el reset/arranque del DSP** | Tras el reset los GPIO quedan como entradas en alta impedancia y el *pull-up* a 5 V del AND de diodos dejaría el driver **habilitado**. La seguridad dependería sólo de que las entradas PWM de los MCP14A0304 estén a 0. Conviene poner **pull-down** en ENABLE_PWMx y en las 16 líneas PWM |
| 2 | Valores de componentes | Casi todo el esquemático tiene valores genéricos (1K, 100pF, 47R). Con 47 Ω a 5 V, un GPIO a 0 en ENABLE tendría que absorber ≈ 90 mA: comprobar el valor real |
| 3 | Rutado del cristal X1 | Corregirlo en la siguiente revisión: el INTOSC2 está especificado a ±3 % y el CAN a 1 Mbit/s tolera unos ±0.8 % |
| 4 | **Pines de la micro SD (GPIO100–103): confirmado incompatible** | SPIC tiene 100 = SIMO, 101 = SOMI, 102 = CLK, 103 = STE; la placa tiene 100 = CS, 102 = DI, 103 = CLK. Recablear en la próxima revisión (§4.9) |
| 5 | GPIO119 usado como ENET_RST# | En el mux es TX_ERR del MII: usarlo como GPIO del CM. No es un error, pero hay que tenerlo en cuenta al configurar el EMAC |
| 6 | Cobertura de comparadores | IM_2, IM_3, IM_4, IM_6, IM_8 no tienen CMPSS utilizable (se cubren con PPB, más lento: ≈ 1 conversión). En una revisión de placa, llevar **todas las corrientes de fase a pines CMPINxP** |
| 7 | Seis corrientes en el ADC-A | Repartir las fases de cada convertidor entre ADC distintos daría muestreo realmente simultáneo |
| 8 | Polaridad de Reset y lógica de Fault | Confirmar con la hoja del driver. Con un driver desconectado el opto no conduce y `dFault` = 1 (**no hay fault**): un driver desconectado no se detecta |
| 9 | Componente del watchdog externo (WDI/WDO) | No aparece en las hojas revisadas; definir ventana y periodo |
| 10 | Uso real del puerto óptico HFBR | Confirmar si es para el sincronismo PWM o para otra cosa |
| 11 | Significado de MV_x e IM_x / ANA_IN_x | 4 tensiones + 4 corrientes por convertidor: definir cuáles son tensión de condensador, de red o de neutro |

---

## 8. Plan de implementación por fases

1. **Esqueleto multinúcleo** (controlCARD F28388D + Typhoon, sin usar EtherCAT ni CLB): CPU1 arranca CPU2 y CM; *heartbeat* por IPC; pinmux con BSP Typhoon.
2. **ePWM + ADC + ISR** en CPU1 con un solo convertidor en lazo abierto (`CTRL = 1`); medir el tiempo del ISR con un GPIO libre.
3. **Port de `ctrl_lib`** a `float` + TMU, con contexto por convertidor; validar CTRL1/CTRL3/PI-VSG contra los resultados de la versión F28335 en Typhoon.
4. **CPU2 con el convertidor 2** (IPC de medidas, sincronismo de ePWM, `TBCLKSYNC` coordinado).
5. **Protecciones HW** (CMPSS, PPB, X-BAR, TZ) y FSM del armario; inyectar faults desde las DO de la HIL.
6. **CM**: CAN con el protocolo actual; después Ethernet.
7. **Paso a la placa real**: BSP del armario, flash de parámetros con calibraciones, pruebas de E/S a baja tensión antes de dar potencia.

## 9. Resultado de los ensayos en el HIL101 (diciembre de 2026)

El detalle está en [F2838x_hysgrid/tests/informe/informe.pdf](F2838x_hysgrid/tests/informe/informe.pdf). Lo que cambia respecto a este documento:

- **Reloj**: INTOSC2 en los tres núcleos (`ti_support/device.c`).
- **DMA**: lleva los resultados del ADC a GS RAM y los índices de modulación a los ePWM, como en el código antiguo.
- **CM**: además del CAN, Ethernet UDP con lwIP (`cm/eth_comm.c`). El CAN tiene prioridad.
- **Banco**: el jumper R26 de la HIL DSP 180 desvía AO2, que no llega a ADCINA1. La corriente de neutro del convertidor 1 entra por AO16.
- **Fondo de escala**: 25 A/V sobre ±1.5 V son ±37.5 A, y 20 kVA a 230 V son 41 A de pico.
