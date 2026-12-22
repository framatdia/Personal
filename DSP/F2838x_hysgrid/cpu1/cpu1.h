/*============================================================================
 *  cpu1.h  -  Declaraciones internas del proyecto de CPU1
 *===========================================================================*/
#ifndef CPU1_H
#define CPU1_H

#include <stdint.h>
#include "app_config.h"
#include "calib.h"
#include "ctrl.h"
#include "conv_fsm.h"
#include "ipc_shared.h"

/*--- Memoria compartida (definida en cpu1_isr.c) --------------------------*/
extern volatile ipc_c1_c2_t g_ipc_c1_c2;
extern volatile ipc_c2_c1_t g_ipc_c2_c1;
extern volatile ipc_c1_cm_t g_ipc_c1_cm;
extern volatile ipc_cm_c1_t g_ipc_cm_c1;

/*--- Estado del convertidor 1 (cpu1_isr.c) --------------------------------*/
extern conv_ctx_t   g_ctx1;
extern conv_fsm_t   g_fsm1;

/* Lo escribe el supervisor (1 kHz) y lo lee la ISR (20 kHz) */
typedef struct
{
    uint16_t    cmd;            /* CMD_xxx                                  */
    uint16_t    ext_fault;
    conv_refs_t refs;
} conv_order_t;

extern volatile conv_order_t g_order[2];    /* [0] conv.1, [1] conv.2       */
extern volatile uint16_t     g_cfg1_pending;
extern volatile uint16_t     g_cfg1_refused;

/* Medidas escaladas del último ciclo (para el supervisor y el log) */
extern volatile float    g_phys[CH_COUNT + 1];     /* [CH_NONE] = 0          */
extern volatile uint16_t g_raw[CH_COUNT + 1];
extern volatile uint32_t g_isr_count;
extern volatile uint32_t g_isr_cycles;

/*--- cpu1_board.c ----------------------------------------------------------*/
void board_init_system(void);       /* relojes, propietarios, pines, arranque CPU2/CM */
void board_set_leg_enable(uint16_t conv, uint16_t on, uint32_t wires);
void board_pulse_leg_reset(uint16_t conv, uint16_t level);
void board_set_led(uint16_t idx, uint16_t on);
uint16_t board_read_din(void);
uint16_t board_read_driver_faults(void);     /* bit k = fault rama k (1 = fallo) */
void board_kick_watchdog(void);

/*--- cpu1_adc.c ------------------------------------------------------------*/
void adc_init(void);
void adc_read_fast(void);           /* buffer de DMA -> g_raw / g_phys         */
extern volatile uint32_t g_dma_late;    /* ciclos en que el DMA no acabó a tiempo */
extern volatile uint32_t g_dma_wait_max;/* máx. vueltas de espera al DMA        */
void adc_read_slow(void);           /* sensores 1..3                           */
void adc_fill_meas(uint16_t conv, conv_meas_t *m);

/*--- dbg_log.c: registrador de transitorios ---------------------------------*/
void dbg_log_init(void);
void dbg_log_step(void);            /* desde la ISR de control                  */

/*--- cpu1_protect.c --------------------------------------------------------*/
void protect_init(void);            /* CMPSS, PPB, Input/ePWM/Output X-BAR     */
uint32_t protect_status(void);      /* qué comparadores están activos ahora    */

/*--- cpu1_isr.c ------------------------------------------------------------*/
void isr_init(void);
__interrupt void isr_adca1_ctrl(void);
__interrupt void isr_epwm1_tz(void);
__interrupt void isr_timer0_slow(void);

/*--- cpu1_supervisor.c -----------------------------------------------------*/
extern volatile uint16_t    g_local_enable;     /* 1: órdenes desde CCS       */
extern volatile ipc_cm_c1_t g_local;
void supervisor_init(void);
void supervisor_step_1ms(void);     /* llamada desde el bucle de fondo         */

#endif /* CPU1_H */
