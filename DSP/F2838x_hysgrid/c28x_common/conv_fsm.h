/*============================================================================
 *  conv_fsm.h  -  Máquina de estados de un convertidor (corre en la ISR de
 *  la CPU dueña de sus ePWM: CPU1 para conv.1, CPU2 para conv.2)
 *
 *      OFF --enable--> READY --run && permiso--> RUN
 *       ^                ^  <------ !run --------  |
 *       |                                          | trip HW / fallo SW /
 *       +---- reset (sin run) ---- FAULT <---------+ fallo externo
 *
 *  - OFF:   PWM disparada, enables de los drivers a 0.
 *  - READY: PWM disparada, enables a 1 (los pone CPU1 según el estado).
 *  - RUN:   PWM liberada y lazos integrando (refs.run = 1).
 *  - FAULT: PWM disparada, enables a 0; se sale con reset y run = 0.
 *===========================================================================*/
#ifndef CONV_FSM_H
#define CONV_FSM_H

#include <stdint.h>

#define CS_OFF      0U
#define CS_READY    1U
#define CS_RUN      2U
#define CS_FAULT    3U

/* Bits de la orden que llega de la FSM del armario (CPU1, 1 kHz) */
#define CMD_ENABLE  0x0001U
#define CMD_RUN     0x0002U
#define CMD_RESET   0x0004U

typedef struct
{
    uint16_t conv;          /* 0 o 1                                        */
    uint16_t state;         /* CS_xxx                                       */
    uint16_t fault;         /* FAULT_xxx que provocó el último paso a FAULT */
    uint16_t not_ready;     /* motivo por el que no arranca (FAULT_xxx)     */
    uint32_t n_trips;
} conv_fsm_t;

void conv_fsm_init(conv_fsm_t *f, uint16_t conv);

/* Un paso. cmd = CMD_xxx; sw_fault = resultado de ctrl_step;
 * ext_fault = fallo impuesto desde fuera (seta, comunicaciones...), 0 si no.
 * Devuelve 1 si el convertidor está en RUN.                                  */
uint16_t conv_fsm_step(conv_fsm_t *f, uint16_t cmd, uint16_t sw_fault,
                       uint16_t ext_fault, uint32_t fsm_bypass, uint32_t wires);

#endif /* CONV_FSM_H */
