/*============================================================================
 *  ctrl.h  -  API de la librería de control
 *
 *  Uso (en la ISR de 20 kHz de cada CPU):
 *      ctrl_step(&ctx, &meas, &refs, &duty);
 *  y fuera de la ISR (tarea lenta), cuando cambie la configuración:
 *      ctrl_set_cfg(&ctx, &cfg);
 *===========================================================================*/
#ifndef CTRL_H
#define CTRL_H

#include "ctrl_types.h"

#ifdef __TMS320C28XX__
/* Código de la ISR en RAM (sección .TI.ramfunc, copiada al arrancar) */
#define CTRL_RAMFUNC    __attribute__((ramfunc))
#else
#define CTRL_RAMFUNC
#endif

/* Inicializa el contexto con una configuración y pone a cero los estados */
void ctrl_init(conv_ctx_t *ctx, const conv_cfg_t *cfg, float ts);

/* Cambia la configuración. Si cambia el modo de control o los hilos y el
 * convertidor está en marcha, devuelve 1 y NO aplica el cambio de modo
 * (las ganancias sí se aplican).                                           */
uint16_t ctrl_set_cfg(conv_ctx_t *ctx, const conv_cfg_t *cfg, uint16_t running);

/* Un paso de control: transformadas, PLL/VSG, controlador, protección por
 * software y monitorización. Devuelve el fallo detectado (FAULT_xxx).      */
uint16_t ctrl_step(conv_ctx_t *ctx, const conv_meas_t *m,
                   const conv_refs_t *r, conv_duty_t *out);

/* Pone a cero integradores y estados (antes: flag == 0) */
void ctrl_reset_states(conv_ctx_t *ctx);

/* 1 si el modo está implementado */
uint16_t ctrl_mode_supported(uint32_t mode);

/*--- Bloques internos (ctrl_*.c) -----------------------------------------*/
void  pll_step(conv_ctx_t *x, uint16_t run, uint16_t vsg_mode);
void  meas_update(conv_ctx_t *x, const conv_meas_t *m);
uint16_t protect_check(conv_ctx_t *x, const conv_meas_t *m, uint16_t run);
void  vsg_omega_filter(conv_ctx_t *x);

void  cc_dq_step(conv_ctx_t *x, float id_ref, float iq_ref, float omega,
                 float l_ff, float kp, float ki, uint16_t run,
                 float *eta_d, float *eta_q);
void  pq_to_idq(float p, float q, float vd, float vq, float *id, float *iq);
void  cc_ab_step(conv_ctx_t *x, const conv_meas_t *m, float p_w, float q_var,
                 uint16_t run, conv_duty_t *out);
void  vc_dq_step(conv_ctx_t *x, float vd_ref, float vq_ref, float omega,
                 uint16_t run, float *eta_d, float *eta_q);

typedef struct
{
    float omega;            /* rad/s                                        */
    float theta;
    float e_q;              /* V, tensión interna (eje q)                   */
    float vd_ref, vq_ref;   /* V  (modos *_VC)                              */
    float id_ref, iq_ref;   /* A  (modos *_CC)                              */
    float p_pu, q_pu;       /* potencia medida (pu)                         */
} vsg_out_t;

void  pi_vsg_step(conv_ctx_t *x, float p_ref_pu, float q_ref_pu,
                  uint16_t run, vsg_out_t *o);
void  swing_step(conv_ctx_t *x, float p_ref_w, float q_ref_var,
                 uint16_t run, vsg_out_t *o);

float statcom_iq_ref(conv_ctx_t *x, float vdc_ref, float vdc, uint16_t run);
void  open_loop_step(conv_ctx_t *x, float amp, conv_duty_t *out);
float pfr_step(const conv_ctx_t *x, float omega);
float pvc_step(conv_ctx_t *x, float vrms);

#endif /* CTRL_H */
