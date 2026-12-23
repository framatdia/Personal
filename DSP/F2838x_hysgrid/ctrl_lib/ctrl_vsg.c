/*============================================================================
 *  ctrl_vsg.c  -  Formación de red: PI-VSG (CTRL3) y ecuación de swing
 *
 *  Origen: CTRL3.c y swing.c. Se porta la misma estructura; cambios:
 *   - todo en float y con contexto por convertidor;
 *   - la omega filtrada (antes u.omega_rads) se calculaba con un estado que
 *     nunca se actualizaba y valía siempre ~omega_b, así que la protección
 *     de frecuencia no actuaba en estos modos. Aquí es un filtro real.
 *  Unidades de Rv y Xv: pu en PI-VSG, ohmios en swing (como en el antiguo).
 *
 *  Las dos leyes hacen lo mismo en cuatro pasos y dejan el resultado en vsg_out_t:
 *    1. Lazo de P -> omega, e integrada, el ángulo interno.
 *    2. Lazo de Q -> tensión interna e_q (en el eje -q: siempre negativa).
 *    3. Impedancia virtual Rv + jXv -> tensión de referencia del condensador
 *       (vd_ref, vq_ref), que usan los modos *_VC.
 *    4. La misma impedancia resuelta en corriente (id_ref, iq_ref), que usan los
 *       modos *_CC. Los *_OL aplican e_q sin más.
 *  Con run = 0 el ángulo sigue al de la red (omega de la PLL): al dar marcha no
 *  hay salto de fase.
 *===========================================================================*/
#include "ctrl.h"
#include "ctrl_math.h"

#define VIRT_I_LPF_NEW   0.02f      /* filtro de la corriente virtual (2.4 ms) */
#define VIRT_I_LPF_OLD   0.98f

/* Guarda el ángulo de este ciclo para la Park del siguiente e integra omega */
static void vsg_theta_update(conv_ctx_t *x, float omega, vsg_out_t *o)
{
    x->vsg_omega = omega;
    x->vsg_theta = wrap_2pi(x->vsg_theta);
    o->theta = x->vsg_theta;
    o->omega = omega;
    x->vsg_sin = sinf(x->vsg_theta);    /* ángulo para la Park del ciclo siguiente */
    x->vsg_cos = cosf(x->vsg_theta);
    x->vsg_theta += omega * x->ts;
    vsg_omega_filter(x);
}

/*----------------------------------------------------------------------------
 * PI-VSG (CTRL3): modos 4 (CC), 15 (VC) y 16 (OL). Consignas en pu.
 *--------------------------------------------------------------------------*/
CTRL_RAMFUNC
void pi_vsg_step(conv_ctx_t *x, float p_ref_pu, float q_ref_pu,
                 uint16_t run, vsg_out_t *o)
{
    const ctrl_gains_t *g = &x->cfg.g;
    const float kv = 1.0f / V_BASE_PK;
    const float ki = 1.0f / x->i_base;
    const float vd = x->vd * kv, vq = x->vq * kv;
    const float id = x->id * ki, iq = x->iq * ki;
    const float rv = g->vsg_rv, xv = g->vsg_xv, e0 = g->vsg_e0;
    float omega_o, p_s, q_s, dv, e_q, den, idr, iqr;

    /* En parado, la frecuencia de la red: el ángulo va enganchado a ella */
    omega_o = (run != 0U) ? 1.0f : (x->pll_omega / x->omega_b);

    p_s = id * vd + iq * vq;
    q_s = id * vq - iq * vd;
    o->p_pu = p_s;
    o->q_pu = q_s;

    /* 1. omega (pu) = omega_o + Kp (P* - P) + Ki int(P* - P) */
    vsg_theta_update(x, (omega_o + g->vsg_kp_p * (p_ref_pu - p_s) + x->vsg_int1) * x->omega_b, o);

    /* 2. E (pu) = 1 + Kp (Q* - Q) + Ki int(Q* - Q). Sin lazo de Q en la rampa de isla */
    dv  = (x->bs_active == 0U) ? (g->vsg_kp_q * (q_ref_pu - q_s) + x->vsg_int3) : 0.0f;
    e_q = x->bs_k + dv;             /* bs_k: rampa del arranque en isla */
    o->e_q = -e_q * e0;

    /* 3. PI-VC: referencia de tensión del condensador */
    o->vd_ref = (       -rv * id + xv * iq) * e0;
    o->vq_ref = (-e_q  + rv * iq - xv * id) * e0;

    /* 4. PI-CC: corriente virtual (portado tal cual del antiguo CTRL 4) */
    den = rv * rv + xv * xv;
    if (den > 1.0e-9f)
    {
        idr = -(xv * e_q + rv * vd + xv * vq) / den;
        iqr = -(rv * e_q + rv * vq - xv * vd) / den;
    }
    else
    {
        idr = 0.0f;
        iqr = 0.0f;
    }
    x->vsg_id_ref_f = idr * VIRT_I_LPF_NEW + x->vsg_id_ref_f * VIRT_I_LPF_OLD;
    x->vsg_iq_ref_f = iqr * VIRT_I_LPF_NEW + x->vsg_iq_ref_f * VIRT_I_LPF_OLD;
    o->id_ref = x->vsg_id_ref_f * x->i_base;
    o->iq_ref = x->vsg_iq_ref_f * x->i_base;

    /* Integradores de P y de Q */
    if (run != 0U)
    {
        x->vsg_int1 += g->vsg_ki_p * (p_ref_pu - p_s) * x->ts;
        if (x->bs_active == 0U) { x->vsg_int3 += g->vsg_ki_q * (q_ref_pu - q_s) * x->ts; }
    }
    else
    {
        x->vsg_int1 = 0.0f;
        x->vsg_int3 = 0.0f;
    }
}

/*----------------------------------------------------------------------------
 * Ecuación de swing: modos 12 (OL), 13 (VC) y 14 (CC). Consignas en W y var.
 *   d(omega)/dt = (1/J) (T + D (omega_ref - omega)),  T = (P* - P)/omega_b
 *--------------------------------------------------------------------------*/
CTRL_RAMFUNC
void swing_step(conv_ctx_t *x, float p_ref_w, float q_ref_var,
                uint16_t run, vsg_out_t *o)
{
    const ctrl_gains_t *g = &x->cfg.g;
    const float rv = g->vsg_rv, xv = g->vsg_xv;
    float p_s, q_s, omega_ref, torque, dv, den, idr, iqr;

    p_s = 1.5f * (x->vd * x->id + x->vq * x->iq);
    q_s = 1.5f * (x->vq * x->id - x->vd * x->iq);
    o->p_pu = p_s / S_BASE_VA;
    o->q_pu = q_s / S_BASE_VA;

    omega_ref = (run != 0U) ? x->omega_b : x->pll_omega;
    torque    = (p_ref_w - p_s) / x->omega_b;
    dv        = (x->bs_active == 0U) ? (g->vsg_kp_q * (q_ref_var - q_s) + x->vsg_int3) : 0.0f;

    if (run != 0U)
    {
        x->vsg_int1 += g->sw_j_inv * (torque + g->sw_d_p * (omega_ref - x->vsg_int1)) * x->ts;
        if (x->bs_active == 0U) { x->vsg_int3 += g->vsg_ki_q * (q_ref_var - q_s) * x->ts; }
    }
    else
    {
        x->vsg_int1 = x->omega_b;
        x->vsg_int3 = 0.0f;
    }

    vsg_theta_update(x, (run != 0U) ? x->vsg_int1 : x->pll_omega, o);

    o->e_q = -g->vsg_e0 * x->bs_k - dv;

    /* 3. S-VC */
    o->vd_ref =          -rv * x->id + xv * x->iq;
    o->vq_ref = o->e_q + (rv * x->iq - xv * x->id);

    /* 4. S-CC: corriente virtual */
    den = rv * rv + xv * xv;
    if (den > 1.0e-9f)
    {
        idr = -(-xv * o->e_q + rv * x->vd + xv * x->vq) / den;
        iqr = -(-rv * o->e_q + rv * x->vq - xv * x->vd) / den;
    }
    else
    {
        idr = 0.0f;
        iqr = 0.0f;
    }
    x->vsg_id_ref_f = idr * VIRT_I_LPF_NEW + x->vsg_id_ref_f * VIRT_I_LPF_OLD;
    x->vsg_iq_ref_f = iqr * VIRT_I_LPF_NEW + x->vsg_iq_ref_f * VIRT_I_LPF_OLD;
    o->id_ref = x->vsg_id_ref_f;
    o->iq_ref = x->vsg_iq_ref_f;
}
