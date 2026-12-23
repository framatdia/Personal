/*============================================================================
 *  ipc_shared.h  -  Estructuras de las MSGRAM entre núcleos
 *
 *  Cada estructura ocupa ella sola su sección (una por sentido), así que
 *  está en la misma dirección en los dos núcleos que la comparten:
 *
 *    CPU1 -> CPU2 : MSGRAM_CPU1_TO_CPU2  (0x03A000, 2 Kpalabras)
 *    CPU2 -> CPU1 : MSGRAM_CPU2_TO_CPU1  (0x03B000)
 *    CPU1 -> CM   : MSGRAM_CPU_TO_CM     (C28x 0x039000 / CM 0x20080000)
 *    CM   -> CPU1 : MSGRAM_CM_TO_CPU     (C28x 0x038000 / CM 0x20082000)
 *
 *  Sólo escribe en cada MSGRAM el núcleo que la posee; el otro sólo lee.
 *  Las estructuras CPU1<->CM sólo usan tipos de 32 bits, para que la
 *  disposición en memoria sea la misma en C28x (palabras de 16 bits) y en
 *  el Cortex-M4 (bytes).
 *
 *  Señalización:
 *    - CPU1 -> CPU2: IPC FLAG0 cada ciclo de 20 kHz (medidas del conv.2
 *      listas) -> interrupción IPC0 en CPU2. FLAG31 para el arranque.
 *    - CPU1 <-> CM: sin interrupciones, por número de secuencia (el CM no
 *      tiene tareas de tiempo real).
 *===========================================================================*/
#ifndef IPC_SHARED_H
#define IPC_SHARED_H

#include <stdint.h>
#include "app_config.h"

/*--------------------------------------------------------------------------
 *  CPU1 <-> CPU2
 *------------------------------------------------------------------------*/
#if defined(__TMS320C28XX__)
#include "ctrl_types.h"

#define IPC_FLAG_MEAS       IPC_FLAG0       /* medidas del conv.2 listas    */
#define IPC_FLAG_BOOT       IPC_FLAG31      /* sincronismo de arranque      */
#define IPC_FLAG_PWM_READY  IPC_FLAG30      /* CPU2 tiene sus ePWM listas   */

typedef struct
{
    uint32_t    seq;            /* ciclo de 20 kHz                          */
    uint16_t    cmd;            /* CMD_xxx para el conv.2                   */
    uint16_t    ext_fault;      /* FAULT_xxx impuesto por CPU1, o 0         */
    conv_meas_t meas;           /* medidas del conv.2 (ya escaladas)        */
    conv_refs_t refs;           /* consignas del conv.2 (run lo pone CPU2)  */
    uint32_t    cfg_seq;        /* cambia cuando hay configuración nueva    */
    conv_cfg_t  cfg;            /* configuración del conv.2                 */
} ipc_c1_c2_t;

typedef struct
{
    uint32_t    seq_done;       /* último seq procesado                     */
    uint32_t    heartbeat;      /* lo incrementa el bucle de fondo de CPU2  */
    uint16_t    state;          /* CS_xxx                                   */
    uint16_t    fault;          /* FAULT_xxx del último disparo             */
    uint16_t    not_ready;      /* motivo por el que no arranca             */
    uint16_t    tripped;        /* ramas con one-shot activo                */
    uint32_t    cfg_seq_applied;
    uint16_t    cfg_refused;    /* cambio de modo rechazado (estaba en RUN) */
    uint16_t    rsvd;
    uint32_t    isr_cycles;     /* duración de la última ISR (SYSCLK)       */
    uint32_t    n_trips;
    conv_mon_t  mon;
} ipc_c2_c1_t;
#endif /* __TMS320C28XX__ */

/*--------------------------------------------------------------------------
 *  CM -> CPU1: órdenes y consignas recibidas por CAN / Ethernet
 *------------------------------------------------------------------------*/
/* Bits de la palabra de órdenes (flags). Son los mismos por CAN, por Ethernet y en
 * g_local.flags. Para dar marcha al conv.1 con consigna de P: 0x01|0x02|0x10 */
#define CMF_START_FSM       0x0001UL    /* habilita el armario (drivers)    */
#define CMF_START_AC1       0x0002UL    /* marcha del conv.1                */
#define CMF_START_AC2       0x0004UL    /* marcha del conv.2                */
#define CMF_SYNC            0x0008UL    /* reservado, sin efecto            */
#define CMF_ENABLE_P_REF    0x0010UL    /* 0: la consigna de P vale 0       */
#define CMF_START_PRIMARY   0x0020UL    /* reservado, sin efecto: P-f y Q-V se
                                           activan con pfr_en y pvc_en      */
#define CMF_RESET           0x0040UL    /* rearme tras fallo                */

/* Una consigna nueva se añade aquí (32 bits), la rellena el CM en can_proto.c o
 * eth_comm.c y la reparte build_orders() en cpu1_supervisor.c               */
typedef struct
{
    uint32_t seq;               /* +1 con cada consigna nueva               */
    uint32_t flags;             /* CMF_xxx                                  */
    uint32_t mode_req[2];       /* 0: no cambiar; si no, CTRL_xxx (no en RUN)*/
    float    p_ref_pu[2];
    float    q_ref_pu[2];
    float    id_ref[2];
    float    iq_ref[2];
    float    vd_ref[2];
    float    vq_ref[2];
    float    vdc_ref;
    float    eta_ol;
    uint32_t rx_count;          /* tramas CAN de consigna recibidas         */
    uint32_t rx_errors;         /* tramas UDP descartadas (formato)         */
    uint32_t src;               /* origen de la última: 1 CAN, 2 Ethernet   */
    uint32_t eth_rx_count;      /* órdenes UDP aceptadas                    */
    uint32_t eth_rx_ignored;    /* órdenes UDP ignoradas por mandar el CAN  */
    uint32_t eth_link;          /* 1: enlace Ethernet activo                */
    uint32_t can_status;        /* registro de estado del DCAN              */
    uint32_t can_busoff_count;  /* recuperaciones de bus-off                */
} ipc_cm_c1_t;

#define CMSRC_NONE          0UL
#define CMSRC_CAN           1UL
#define CMSRC_ETH           2UL

/*--------------------------------------------------------------------------
 *  CPU1 -> CM: estado y medidas para CAN / Ethernet
 *------------------------------------------------------------------------*/
typedef struct
{
    uint32_t heartbeat;         /* +1 cada 1 ms (tarea lenta de CPU1)       */
    uint32_t device;
    uint32_t conv_mask;
    uint32_t conv_state[2];
    uint32_t conv_fault[2];
    uint32_t conv_not_ready[2];
    uint32_t conv_mode[2];
    uint32_t din;               /* entradas digitales (bit k = DIG_IN_k+1)  */
    uint32_t cm_seq_seen;       /* último seq de consignas aplicado         */
    float    p[2], q[2], omega[2];
    float    vrms[6];           /* conv1 a,b,c, conv2 a,b,c                 */
    float    irms[6];
    float    vdc, vdc2;
    float    idc[3];
    float    sens[3];
} ipc_c1_cm_t;

#endif /* IPC_SHARED_H */
