/*============================================================================
 *  drv_pwm.h  -  ePWM de un convertidor (4 ramas). Lo usan CPU1 (conv.1,
 *  ePWM1..4) y CPU2 (conv.2, ePWM5..8). Cada CPU sólo toca sus ePWM.
 *
 *  Rama: a, b, c, n  ->  ePWM(4k+1) .. ePWM(4k+4)
 *  Complementaria activa en alto, tiempo muerto EPWM_DB_COUNTS.
 *  Disparo: TRIP4 (conv.1) / TRIP5 (conv.2) y TRIP7 (común) -> DCAEVT1 ->
 *  one-shot -> A = B = 0. Las fuentes de cada TRIP las configura CPU1 en la
 *  ePWM X-BAR (cpu1_protect.c).
 *===========================================================================*/
#ifndef DRV_PWM_H
#define DRV_PWM_H

#include <stdint.h>
#include "ctrl_types.h"

#define PWM_LEG_A   0U
#define PWM_LEG_B   1U
#define PWM_LEG_C   2U
#define PWM_LEG_N   3U

/* Configura las 4 ePWM del convertidor conv (0 o 1) y las deja disparadas
 * (salidas a 0). Llamar con TBCLKSYNC = 0.                                  */
void pwm_conv_init(uint16_t conv);

/* Escribe los CMPA a partir de eta en [-1, 1] */
void pwm_conv_set_duty(uint16_t conv, const conv_duty_t *d);

/* Fuerza el disparo one-shot de las 4 ramas (salidas a 0) */
void pwm_conv_trip(uint16_t conv);

/* Rearma: borra el one-shot de las fases y, con 4 hilos, del neutro.
 * Con 3 hilos la rama de neutro sigue disparada.                            */
void pwm_conv_release(uint16_t conv, uint32_t wires);

/* Máscara de ramas con el one-shot activo (bit0 = a ... bit3 = n) */
uint16_t pwm_conv_tripped(uint16_t conv);

/* 1 si el disparo ha venido del HW (DCAEVT1) y no de software */
uint16_t pwm_conv_hw_trip(uint16_t conv);
void pwm_conv_tz_ack(uint16_t conv);     /* fin de la ISR de trip             */

#endif /* DRV_PWM_H */
