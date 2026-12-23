/*============================================================================
 *  ctrl_types.h  -  Tipos de la librería de control (independiente del HW)
 *
 *  La librería no toca registros: recibe medidas en unidades físicas y
 *  devuelve índices de modulación eta en [-1, 1] por rama. La usan CPU1
 *  (conv.1) y CPU2 (conv.2) con un contexto por convertidor, y se puede
 *  compilar en un PC para pruebas unitarias.
 *
 *  Convenios (los del código antiguo):
 *   - Corriente positiva: del convertidor hacia la red.
 *   - Clarke invariante en amplitud: las componentes son valores de pico.
 *   - Ángulo con la tensión en el eje -q: vd = 0, vq = -V. Por eso iq < 0
 *     entrega potencia activa e id < 0 entrega reactiva.
 *       p = 1.5 (vd id + vq iq)        q = 1.5 (vq id - vd iq)
 *===========================================================================*/
#ifndef CTRL_TYPES_H
#define CTRL_TYPES_H

#include <stdint.h>
#include "app_config.h"

/* Medidas de un convertidor (A, V) */
typedef struct
{
    float ia, ib, ic, in;   /* A  después del condensador; in: neutro         */
    float va, vb, vc, v4;   /* V  fase-neutro en el punto de conexión; v4 sólo en la
                                  placa del armario                          */
    float vdc;              /* bus de continua común (VM_DC_1)              */
    float vdc2;             /* VM_DC_2                                      */
} conv_meas_t;

/* Consignas de un convertidor. Las rellena build_orders() (cpu1_supervisor.c) con
 * lo que llega por CAN, Ethernet o g_local; para una consigna nueva hay que
 * añadirla aquí, en ipc_cm_c1_t y en esa función.                           */
typedef struct
{
    uint16_t run;           /* 1: PWM liberada y lazos integrando
                               (antes state.PWM_enabled && start_AC)        */
    uint16_t sync;          /* reservado (antes consignas.sync)             */
    uint16_t enable_p_ref;  /* 0: P_ref = 0 (antes enable_P_ref)            */
    uint16_t rsvd;
    float p_ref_pu;         /* potencia activa (pu de S_BASE)               */
    float q_ref_pu;         /* potencia reactiva (pu)                       */
    float id_ref;           /* A   (CTRL_CC_DQ, STATCOM)                    */
    float iq_ref;           /* A   (CTRL_CC_DQ)                             */
    float vd_ref;           /* V   (CTRL_VC_DQ)                             */
    float vq_ref;           /* V   (CTRL_VC_DQ)                             */
    float vdc_ref;          /* V   (STATCOM)                                */
    float eta_ol;           /* amplitud en lazo abierto (CTRL_OPEN_LOOP)    */
} conv_refs_t;

/* Salida: índice de modulación por rama, eta en [-1, 1].
 * duty = TBPRD * (eta + 1) / 2                                             */
typedef struct
{
    float a, b, c, n;
} conv_duty_t;

/* Códigos de fallo por software (antes Fault_Type del state_mach) */
#define FAULT_NONE          0U
#define FAULT_OVERCURRENT   1U
#define FAULT_AC_UNDERVOLT  2U
#define FAULT_AC_OVERVOLT   3U
#define FAULT_UNDERFREQ     4U
#define FAULT_OVERFREQ      5U
#define FAULT_DRIVER        6U
#define FAULT_DC_UNDERVOLT  7U
#define FAULT_DC_OVERVOLT   8U
#define FAULT_HW_TRIP       9U   /* CMPSS / PPB / fault de driver por HW     */
#define FAULT_COMM_TIMEOUT  10U  /* sin consignas CAN                        */
#define FAULT_IPC           11U  /* CPU2 no responde                         */
#define FAULT_ESTOP         12U  /* seta de emergencia                       */
#define FAULT_CONFIG        13U  /* modo de control no soportado             */

/* Magnitudes para monitorización (CAN, Ethernet, CCS) */
typedef struct
{
    float p;                /* W                                            */
    float q;                /* var                                          */
    float omega;            /* rad/s (de la PLL o del VSG según el modo)    */
    float theta;            /* rad                                          */
    float vd, vq, id, iq;
    float vrms[3];          /* V rms por fase (ventana de un ciclo)         */
    float irms[3];
    float p_pfr_pu;         /* aportación del lazo P-f                      */
    float q_pvc_pu;         /* aportación del lazo Q-V                      */
    uint16_t fault;         /* FAULT_xxx                                    */
    uint16_t ready;         /* 1: se cumplen las condiciones para arrancar  */
} conv_mon_t;

/*--------------------------------------------------------------------------
 *  Estado interno (no tocar desde fuera de ctrl_lib)
 *------------------------------------------------------------------------*/
typedef struct
{
    float y1, y2, u1;       /* resonante discreto (antes y_aux_1, y_aux_2)  */
} res_state_t;

/* Contexto de un convertidor: todo lo que recuerda de un ciclo al siguiente.
 * CPU1 tiene g_ctx1 y CPU2, g_ctx2. Los estados de un controlador nuevo se
 * declaran aquí y se ponen a cero en ctrl_reset_states() (ctrl.c).          */
typedef struct
{
    /* Configuración en uso (copia; se actualiza con ctrl_set_cfg) */
    conv_cfg_t cfg;
    float      ts;          /* s, periodo de control: 50 us                  */
    float      omega_b;     /* 2*pi*F_BASE                                   */
    float      i_base;      /* A pico                                        */

    /* Transformadas del ciclo actual */
    float v_al, v_be, i_al, i_be;   /* alfa-beta (V, A)                      */
    float sin_t, cos_t;             /* ángulo usado en la Park de este ciclo  */
    float vd, vq, id, iq;           /* dq (V, A)                             */
    float vdc_inv2;         /* 2/Vdc: pasa de voltios a índice de modulación */

    /* PLL SRF / estimador de frecuencia */
    float pll_theta;        /* rad                                          */
    float pll_omega;        /* rad/s, salida del PI                         */
    float pll_omega_f;      /* rad/s, filtrada                              */
    float pll_int;          /* rad/s, integrador (parte de omega_b)         */

    /* CTRL1 (corriente dq): integradores, V */
    float cc_int_d, cc_int_q;

    /* CTRL2: integradores del lazo de tensión (A) y del de corriente (V) */
    float vc_int_vd, vc_int_vq, vc_int_cd, vc_int_cq;

    /* PI-VSG / swing */
    float vsg_int1;         /* PI-VSG: incremento de omega (pu)
                               swing:  omega (rad/s)                        */
    float vsg_theta;        /* rad, ángulo interno                          */
    float vsg_int3;         /* incremento de tensión (pu en PI-VSG, V en swing) */
    float vsg_omega;        /* rad/s                                        */
    float vsg_omega_f;      /* rad/s, filtrada: la que vigila la protección  */
    float vsg_sin, vsg_cos; /* ángulo que usará la Park del ciclo siguiente  */
    float vsg_id_ref_f, vsg_iq_ref_f;   /* corriente virtual filtrada (*_CC) */
    uint16_t vsg_valid;     /* sin uso                                      */
    uint16_t bs_active;     /* 1: arranque en isla (barra muerta o en rampa) */
    float bs_k;             /* tensión interna, 0..1 de vsg_e0              */
    float bs_t;             /* s desde que acabó la rampa                   */

    /* Alfa-beta PR */
    res_state_t pr_al, pr_be, pr_n, pr3_al, pr3_be, pr3_n;
    float pr_c1, pr_tc1;    /* 2cos(wTs), Ts*cos(wTs), fundamental          */
    float pr_c3, pr_tc3;    /* 3er armónico                                 */

    /* STATCOM */
    float st_int;           /* A, integrador del lazo de tensión de bus     */

    /* Lazo abierto */
    float ol_theta;         /* rad                                          */

    /* Consignas con rampa */
    float p_ref_r, q_ref_r; /* pu                                           */

    /* PVC: filtro de tensión */
    float pvc_vf;           /* V eficaces                                   */

    /* RMS (ventana de un ciclo de la fundamental) */
    float rms_acc_v[3], rms_acc_i[3];
    uint16_t rms_n, rms_len;

    /* Potencia filtrada */
    float p_f, q_f;         /* W, var                                       */

    conv_mon_t mon;
} conv_ctx_t;

#endif /* CTRL_TYPES_H */
