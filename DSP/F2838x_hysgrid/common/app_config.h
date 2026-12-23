/*============================================================================
 *  app_config.h  -  ARCHIVO DE CONFIGURACIÓN GENERAL DEL FIRMWARE
 *
 *  Equivale al antiguo type_structs.h: todo lo que se cambia al pasar de un
 *  equipo a otro o de un ensayo a otro está aquí.
 *
 *  Hay dos niveles:
 *    A) Opciones de COMPILACIÓN (#define): equipo (DEVICE), y por tanto placa
 *       y pinout. Cambiarlas obliga a recompilar CPU1, CPU2 y CM.
 *    B) Valores POR DEFECTO de la configuración en TIEMPO DE EJECUCIÓN.
 *       Se copian al arrancar en la variable global g_cfg (app_config.c), que
 *       se puede modificar desde el Expressions/Watch de CCS o por CAN:
 *         - qué convertidores se usan (uno o los dos),
 *         - qué controlador usa cada convertidor,
 *         - ganancias, límites de protección, rampas...
 *       Los cambios de controlador o de número de hilos sólo se aplican con el
 *       convertidor parado (estado OFF/READY); las ganancias, en cualquier
 *       momento (se copian al contexto del controlador una vez por ciclo de
 *       1 ms, nunca a mitad de una ISR).
 *
 *  Este archivo lo compilan CPU1, CPU2 (C28x) y el CM (Cortex-M4). Sólo usa
 *  tipos de <stdint.h> y float.
 *===========================================================================*/
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include <stdint.h>

/*============================================================================
 *  A) OPCIONES DE COMPILACIÓN
 *===========================================================================*/

/*--- A.1 Equipo -------------------------------------------------------------
 * Igual que el antiguo DEVICE: elige placa (pinout), juego de calibraciones
 * y dirección CAN. Para añadir un armario: nueva constante aquí, una fila en
 * calib.c (g_calib_table) y su ID en DEVICE_CAN_NODE.
 * También se puede fijar desde la línea de compilación: --define=DEVICE=2   */
#define DEV_TYPHOON         0   /* HIL Typhoon + HIL DSP 180 + controlCARD F28388D */
#define DEV_ARMARIO_1       1   /* placa de armario (F28384D), armario 1           */
#define DEV_ARMARIO_2       2
#define DEV_ARMARIO_3       3
#define DEV_COUNT           4

#ifndef DEVICE
#define DEVICE              DEV_TYPHOON
#endif

/* Placa que corresponde a cada equipo (fija el pinout, ver board_pins.h) */
#define BOARD_ARMARIO       1
#define BOARD_TYPHOON       2
#if (DEVICE == DEV_TYPHOON)
#define BOARD               BOARD_TYPHOON
#else
#define BOARD               BOARD_ARMARIO
#endif

/* Nodo CAN del equipo: los ID de los mensajes se calculan a partir de él
 * (ver can_proto.h). En el código antiguo: 1 + 4*(DEVICE-5) para ALLT.     */
#define DEVICE_CAN_NODE(dev)   ((uint32_t)(dev))

/* Periféricos que existen en el F28388D (Typhoon) pero NO en el F28384D
 * (placa). Se dejan a 0 siempre: así el firmware que se prueba en el HIL es
 * el mismo que irá a la placa. Ver ARQUITECTURA_F2838x.md, apartado 6.        */
#define HAS_ESC             0   /* EtherCAT                                   */
#define HAS_CLB             0   /* Configurable Logic Block                   */

/*--- A.2 Temporización ------------------------------------------------------*/
#define SYSCLK_HZ           200000000UL     /* CPU1/CPU2                      */
#define EPWMCLK_HZ          100000000UL     /* EPWMCLKDIV = /2                */
#define TBCLK_HZ            EPWMCLK_HZ      /* CLKDIV = HSPCLKDIV = 1         */
#define F_SW_HZ             10000UL         /* frecuencia de conmutación      */
/* Up-down: TBPRD = TBCLK / (2 fsw). El ADC se dispara en CTR=0 y CTR=PRD:
 * el control va a 2*fsw = 20 kHz (Ts = 50 us), como en el código antiguo.  */
#define EPWM_TBPRD          ((uint16_t)(TBCLK_HZ / (2UL * F_SW_HZ)))
#define CTRL_FS_HZ          (2UL * F_SW_HZ)
#define CTRL_TS             (1.0f / (float)CTRL_FS_HZ)
#define DEADTIME_NS         1000UL          /* tiempo muerto (1 us = 100 ctas)*/
#define EPWM_DB_COUNTS      ((uint16_t)((DEADTIME_NS * (TBCLK_HZ / 1000000UL)) / 1000UL))
#define SLOW_TASK_HZ        1000UL          /* FSM del armario, CPU-Timer0    */

/*--- A.3 Sincronismo externo (fibra, GPIO34 SYNCO / GPIO35 SYNCI) -----------
 * 0: ePWM1 es maestro y saca su SYNCOUT por GPIO34.
 * 1: ePWM1 se sincroniza con la entrada GPIO35 (EXTSYNCIN1).                */
#define EXT_SYNC_IN         0
#define EXT_SYNC_OUT        1

/*--- A.4 Protecciones por hardware (CMPSS + PPB) ----------------------------
 * Umbrales en unidades físicas; cpu1_protect.c los pasa a cuentas del ADC
 * con la calibración del equipo. Actúan sin software.
 *
 * OJO con el fondo de escala: con 25 A/V y 1.5 V de offset el ADC sólo ve
 * +-37.5 A, y con 50 A/V (continua) +-75 A. Un umbral mayor no dispararía
 * nunca, así que limits_counts() lo recorta a HW_TRIP_MARGIN_CNT cuentas de
 * los extremos (36.6 A y 73.2 A): una señal saturada siempre dispara.       */
#define HW_TRIP_I_PHASE_A   35.0f   /* |i| de fase (A, pico)                   */
#define HW_TRIP_I_DC_A      70.0f   /* |i| de continua (A)                     */
#define HW_TRIP_MARGIN_CNT  50U     /* margen a 0 y a 4095 (cuentas del ADC)   */
#define HW_TRIP_VDC_V       850.0f  /* sobretensión de bus (V)                 */
#define HW_TRIP_FILTER_SAMP 3U      /* muestras del filtro digital del CMPSS   */

/*--- A.5 Depuración ---------------------------------------------------------*/
/* Registrador de CPU1 (dbg_log.c): DBG_LOG_CH canales float en GS RAM, con
 * selección de variable en tiempo de ejecución y disparo por cambio de estado */
#define DBG_LOG_CH          8U
#define DBG_LOG_LEN         1000U

/*--- A.6 Ethernet (CM) ------------------------------------------------------
 * UDP sobre lwIP, IP fija. El armario escucha órdenes en ETH_PORT_CMD (de
 * cualquier origen) y manda su estado sólo a ETH_REMOTE_IP:ETH_PORT_STATUS.
 * Direcciones como 0xAABBCCDD = AA.BB.CC.DD.                                 */
#define ETH_LOCAL_IP        (0xC0A80014UL + (uint32_t)DEVICE)  /* 192.168.0.20+DEVICE */
#define ETH_NETMASK         0xFFFFFF00UL
#define ETH_GATEWAY         0x00000000UL
#define ETH_REMOTE_IP       0xC0A8000AUL    /* 192.168.0.10 (HIL / maestro)   */
#define ETH_PORT_CMD        5001U
#define ETH_PORT_STATUS     5002U
#define ETH_TX_PERIOD_MS    10U

/*============================================================================
 *  B) CONFIGURACIÓN EN TIEMPO DE EJECUCIÓN (valores por defecto)
 *===========================================================================*/

/*--- B.1 Convertidores activos ----------------------------------------------
 * bit0 = convertidor 1 (CPU1, ePWM1..4), bit1 = convertidor 2 (CPU2, ePWM5..8)
 * 0x1: sólo conv.1   0x2: sólo conv.2   0x3: los dos                        */
#define CONV_MASK_DEFAULT   0x3U

/*--- B.2 Controlador de cada convertidor ------------------------------------
 * Misma numeración que el antiguo CTRL (5, 6 y 7 eran del DC/DC y no se
 * portan: esta placa no tiene convertidor DC/DC).                           */
/* Números libres para controladores nuevos: 9 y de 17 en adelante (por CAN el modo
 * viaja en un byte). Los pasos para añadir uno están en tests/docs/manual_uso.pdf   */
#define CTRL_NONE           0U   /* sin controlador: índice 0 en todas las ramas */
#define CTRL_OPEN_LOOP      1U   /* senoidal en lazo abierto (eta_ol)          */
#define CTRL_CC_DQ          2U   /* CTRL1: lazo de corriente dq, refs id/iq    */
#define CTRL_CC_PQ          3U   /* CTRL1 con refs P/Q                         */
#define CTRL_PI_VSG_CC      4U   /* PI-VSG (CTRL3) + corriente virtual + CTRL1 */
#define CTRL_CC_AB          8U   /* lazo de corriente alfa-beta (PR), refs P/Q */
#define CTRL_VC_DQ          10U  /* CTRL2: tensión + corriente dq, refs vd/vq  */
#define CTRL_STATCOM        11U  /* regulación de Vdc + iq                     */
#define CTRL_S_OL           12U  /* ecuación de swing en lazo abierto          */
#define CTRL_S_VC           13U  /* swing + CTRL2                              */
#define CTRL_S_CC           14U  /* swing + corriente virtual + CTRL1          */
#define CTRL_PI_VSG_VC      15U  /* PI-VSG + CTRL2                             */
#define CTRL_PI_VSG_OL      16U  /* PI-VSG en lazo abierto                     */

#define CONV1_CTRL_DEFAULT  CTRL_PI_VSG_VC
#define CONV2_CTRL_DEFAULT  CTRL_PI_VSG_VC

/* Hilos: 3 = rama de neutro parada (enable a 0); 4 = rama de neutro activa */
#define CONV_WIRES_DEFAULT  3U

/* Modulación: 0 = senoidal; 1 = senoidal con inyección de secuencia cero
 * (min-max, equivalente a SVPWM; sólo con 3 hilos)                           */
#define MODULATION_DEFAULT  0U

/* Lazos externos (antiguos PFR / PVC) */
#define PFR_DEFAULT         0U   /* regulación primaria de frecuencia (P-f)   */
#define PVC_DEFAULT         1U   /* regulación de tensión (Q-V)               */

/* Arranque en isla con la barra muerta, en los modos que forman la tensión (12, 13,
 * 15 y 16; los de corriente virtual, 4 y 14, no son estables en isla):
 * 0 = no se permite (hace falta tensión de red para dar marcha);
 * 1 = se permite, y la tensión interna sube en rampa (g.ramp_v_pu_s).
 * Los modos 15 y 16 necesitan además pfr_en = 1: sin P-f la frecuencia de la
 * isla no tiene punto de equilibrio. Si falta, se rechaza con el motivo 13.  */
#define BLACK_START_DEFAULT 0U

/* Funcionamiento sin FSM (antiguo FSM == 0): la PWM se libera en cuanto se
 * da marcha sin comprobar límites. SÓLO para pruebas en el HIL.             */
#define FSM_BYPASS_DEFAULT  0U

/*--- B.3 Bases ----------------------------------------------------------------*/
#define S_BASE_VA           20000.0f
#define V_BASE_PK           326.5986f    /* 400*sqrt(2/3) (230.94 V eficaces)   */
#define F_BASE_HZ           50.0f

/*--- B.4 Tipos de la configuración en tiempo de ejecución --------------------*/

/* Filtro, ganancias, límites y rampas de un convertidor.
 *
 * Todos los campos son float (32 bits): el bloque se copia tal cual por MSGRAM
 * de CPU1 a CPU2. Al añadir uno (siempre float) hay que darle valor en
 * app_config.c y recompilar los TRES núcleos: cambia el tamaño de la estructura.
 *
 * Entre corchetes, los modos que usan cada grupo. "pu" es por unidad de las
 * bases del punto B.3. Las ganancias integrales se multiplican por Ts dentro del
 * control: están en unidades de tiempo continuo, no hay que discretizarlas.    */
typedef struct
{
    /* Filtro LCL, lado convertidor [10, 13 y 15: desacoplos de CTRL2] */
    float l_conv;           /* H        inductancia de lado convertidor       */
    float c_filt;           /* F        condensador                           */

    /* PLL SRF: omega = pll_kp*vd + integral(pll_ki*vd) [los que siguen a la red;
     * en los de formación de red sólo estima la frecuencia antes de la marcha] */
    float pll_kp;           /* rad/s/V                                        */
    float pll_ki;           /* rad/s^2/V                                      */
    float pll_lpf;          /* 0..1     filtro de omega: w += k (w_pll - w)    */

    /* CTRL1: PI de corriente en dq [2, 3, 4, 11 y 14] */
    float cc_kp;            /* V/A                                            */
    float cc_ki;            /* V/(A s)                                        */
    float cc_l_ff;          /* H        inductancia del desacoplo cruzado     */

    /* PR de corriente en alfa-beta y en el neutro [8] */
    float pr_kp;            /* V/A                                            */
    float pr_ki;            /* V/(A s)  resonante de la fundamental           */
    float pr_ki3;           /* V/(A s)  resonante del 3er armónico (0 = no)   */

    /* CTRL2: PI de tensión del condensador y, dentro, PI de corriente
     * [10, 13 y 15] */
    float vc_kv_p;          /* A/V      lazo de tensión                       */
    float vc_kv_i;          /* A/(V s)                                        */
    float vc_kc_p;          /* V/A      lazo de corriente                     */
    float vc_kc_i;          /* V/(A s)                                        */

    /* Formación de red [PI-VSG: 4, 15 y 16; swing: 12, 13 y 14].
     * OJO: las unidades de Kq, Rv y Xv dependen de la familia (PI-VSG en pu;
     * swing en V, var y ohmios). cfg_vsg_mode_defaults() pone las de cada modo. */
    float vsg_kp_p;         /* pu w/pu P       proporcional de P (PI-VSG)     */
    float vsg_ki_p;         /* pu w/(pu P s)   integral de P: inercia (PI-VSG)*/
    float vsg_kp_q;         /* pu V/pu Q | V/var          proporcional de Q   */
    float vsg_ki_q;         /* pu V/(pu Q s) | V/(var s)  integral de Q       */
    float vsg_rv;           /* pu | ohm        resistencia virtual            */
    float vsg_xv;           /* pu | ohm        reactancia virtual             */
    float vsg_e0;           /* V (pico)        tensión interna en vacío       */
    float sw_j_inv;         /* 1/(kg m^2)      inversa de la inercia (swing)  */
    float sw_d_p;           /* N m s/rad       amortiguamiento (swing)        */

    /* STATCOM: PI de la tensión de bus, da la iq de referencia [11] */
    float st_kp_dc;         /* A/V                                            */
    float st_ki_dc;         /* A/(V s)                                        */

    /* Lazos externos [los modos con consigna P/Q: 3, 4, 8 y 12 a 16].
     * P-f actúa si pfr_en = 1 y Q-V si pvc_en = 1                             */
    float pfr_db;           /* pu       banda muerta de frecuencia            */
    float pfr_k;            /* pu P/pu f    inversa del estatismo              */
    float pvc_db;           /* pu       banda muerta de tensión               */
    float pvc_k;            /* pu Q/pu V                                      */

    /* Rampas de consignas */
    float ramp_p_pu_s;      /* pu/s     potencia activa                       */
    float ramp_q_pu_s;      /* pu/s     potencia reactiva                     */
    float ramp_v_pu_s;      /* pu/s     tensión interna, arranque en isla     */

    /* Protección por software (2ª capa: la 1ª, por hardware, está en A.4).
     * Fuera de estos márgenes el convertidor no arranca y, en marcha, dispara */
    float lim_vdc_min;      /* V        fallo 7                               */
    float lim_vdc_max;      /* V        fallo 8                               */
    float lim_vrms_min;     /* V        fallo 2 (eficaz por fase; 0 = sin él) */
    float lim_vrms_max;     /* V        fallo 3                               */
    float lim_ipk_max;      /* A (pico) fallo 1, fases y neutro               */
    float lim_omega_min;    /* rad/s    fallo 4                               */
    float lim_omega_max;    /* rad/s    fallo 5                               */

    float eta_max;          /* 0..1     saturación del índice de modulación   */
} ctrl_gains_t;

/* Configuración de un convertidor */
typedef struct
{
    uint32_t     ctrl_mode;     /* CTRL_xxx                                   */
    uint32_t     wires;         /* 3 o 4                                      */
    uint32_t     modulation;    /* MODULATION_xxx                             */
    uint32_t     pfr_en;
    uint32_t     pvc_en;
    uint32_t     bstart_en;     /* BLACK_START_DEFAULT: marcha con la barra muerta */
    uint32_t     fsm_bypass;
    ctrl_gains_t g;
} conv_cfg_t;

/* Configuración global */
typedef struct
{
    uint32_t   device;          /* DEVICE con el que se compiló (informativo) */
    uint32_t   conv_mask;       /* bit0 conv.1, bit1 conv.2                    */
    uint32_t   can_timeout_ms;  /* sin órdenes (CAN o Ethernet) -> fallo 10    */
    uint32_t   seq;             /* se incrementa en cada cambio (ver cfg_commit)*/
    conv_cfg_t conv[2];
} app_cfg_t;

/* Variable global de configuración (definida en app_config.c).
 * Para cambiar algo en caliente desde CCS: modificar el campo y después
 * incrementar g_cfg.seq (o llamar a cfg_commit()).                          */
/* Lo que se escribe aquí se pierde al reiniciar: los valores permanentes son los
 * de app_config.c. El modo y los hilos sólo cambian con el convertidor parado.
 * Al escribir ctrl_mode a mano NO se recargan los parámetros propios del modo;
 * para eso, pedir el modo por CAN, Ethernet o g_local.mode_req.              */
extern volatile app_cfg_t g_cfg;

void cfg_load_defaults(void);
void cfg_commit(void);

/* Carga los parámetros que en el código antiguo dependían de CTRL (Xv, Rv,
 * Kp_q, Ki_q, límites de Vdc). Llamarla al cambiar ctrl_mode si se quieren
 * los valores de partida de ese modo. Repone también los límites comunes, así
 * que al salir de STATCOM o VC_DQ no quedan los límites de esos modos.      */
void cfg_vsg_mode_defaults(ctrl_gains_t *g, uint32_t mode);

#endif /* APP_CONFIG_H */
