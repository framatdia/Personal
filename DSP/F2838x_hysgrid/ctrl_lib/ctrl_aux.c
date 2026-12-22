/*============================================================================
 *  ctrl_aux.c  -  Lazo abierto y lazos externos P-f (PFR) y Q-V (PVC)
 *
 *  Origen: OPEN_LOOP.c y external_loops.c
 *===========================================================================*/
#include "ctrl.h"
#include "ctrl_math.h"

#define PVC_VF_NEW      0.02f       /* filtro de la tensión rms (antes 0.02/0.98) */
#define PVC_Q_MAX_PU    1.0f
#define V_NOM_RMS       (V_BASE_PK * 0.707106781f)

/* Senoidal trifásica de 50 Hz y amplitud amp (antes tabla de 1600 pasos) */
CTRL_RAMFUNC
void open_loop_step(conv_ctx_t *x, float amp, conv_duty_t *out)
{
    const float th = x->ol_theta;
    out->a = amp * sinf(th);
    out->b = amp * sinf(th - 2.094395102f);
    out->c = amp * sinf(th + 2.094395102f);
    out->n = 0.0f;
    x->ol_theta = wrap_2pi(th + x->omega_b * x->ts);
}

/* Regulación primaria de frecuencia: p (pu) = K * (w_b - w)/w_b fuera de la
 * banda muerta (sin descontar la banda, como el antiguo).                   */
CTRL_RAMFUNC
float pfr_step(const conv_ctx_t *x, float omega)
{
    const ctrl_gains_t *g = &x->cfg.g;
    const float dw = (x->omega_b - omega) / x->omega_b;
    if (fabsf(dw) >= g->pfr_db)
    {
        return g->pfr_k * dw;
    }
    return 0.0f;
}

/* Regulación de tensión: q (pu) = K * (dV - banda) con dV en pu de 230 V */
CTRL_RAMFUNC
float pvc_step(conv_ctx_t *x, float vrms)
{
    const ctrl_gains_t *g = &x->cfg.g;
    float dv, q = 0.0f;

    x->pvc_vf += PVC_VF_NEW * (vrms - x->pvc_vf);
    dv = (V_NOM_RMS - x->pvc_vf) / V_NOM_RMS;

    if (dv >= g->pvc_db)
    {
        q = g->pvc_k * (dv - g->pvc_db);
    }
    else if (dv <= -g->pvc_db)
    {
        q = g->pvc_k * (dv + g->pvc_db);
    }
    return satf(q, -PVC_Q_MAX_PU, PVC_Q_MAX_PU);
}
