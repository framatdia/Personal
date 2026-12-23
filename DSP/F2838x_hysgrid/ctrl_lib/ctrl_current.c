/*============================================================================
 *  ctrl_current.c  -  Lazos de corriente y tensión
 *
 *  Origen: CTRL1.c, CTRL1_PQ.c, CTRL1_alpha_beta.c, CTRL2.c, STATCOM.c
 *  (rama MODULATION == 0 del código antiguo).
 *===========================================================================*/
#include "ctrl.h"
#include "ctrl_math.h"

#define INT_LIM_V   1000.0f     /* anti-windup de los integradores (V)       */
#define INT_LIM_A   500.0f      /* anti-windup de los integradores (A)       */

/*----------------------------------------------------------------------------
 * CTRL1: PI de corriente en dq con desacoplo y prealimentación de tensión.
 *   v_d = -w L iq + vd + kp (id* - id) + int_d
 *   v_q =  w L id + vq + kp (iq* - iq) + int_q
 *   eta = 2 v / Vdc
 *--------------------------------------------------------------------------*/
CTRL_RAMFUNC
void cc_dq_step(conv_ctx_t *x, float id_ref, float iq_ref, float omega,
                float l_ff, float kp, float ki, uint16_t run,
                float *eta_d, float *eta_q)
{
    const float ed = id_ref - x->id;
    const float eq = iq_ref - x->iq;

    *eta_d = x->vdc_inv2 * (-omega * l_ff * x->iq + x->vd + kp * ed + x->cc_int_d);
    *eta_q = x->vdc_inv2 * ( omega * l_ff * x->id + x->vq + kp * eq + x->cc_int_q);

    if (run != 0U)
    {
        x->cc_int_d = satf(x->cc_int_d + ki * ed * x->ts, -INT_LIM_V, INT_LIM_V);
        x->cc_int_q = satf(x->cc_int_q + ki * eq * x->ts, -INT_LIM_V, INT_LIM_V);
    }
    else
    {
        x->cc_int_d = 0.0f;
        x->cc_int_q = 0.0f;
    }
}

/*----------------------------------------------------------------------------
 * P, Q (W, var) -> id, iq (A) con p = 1.5(vd id + vq iq), q = 1.5(vq id - vd iq)
 *--------------------------------------------------------------------------*/
CTRL_RAMFUNC
void pq_to_idq(float p, float q, float vd, float vq, float *id, float *iq)
{
    const float den = vd * vd + vq * vq;
    if (den < 100.0f)           /* < 10 V: sin tensión no hay referencia     */
    {
        *id = 0.0f;
        *iq = 0.0f;
        return;
    }
    *id = TWO_THIRDS_F * (p * vd + q * vq) / den;
    *iq = TWO_THIRDS_F * (p * vq - q * vd) / den;
}

/*----------------------------------------------------------------------------
 * Resonante discreto (invariante al impulso de s/(s^2+w^2)), como el antiguo:
 *   y = u Ts - u[-1] Ts cos(wTs) + 2cos(wTs) y[-1] - y[-2]
 *--------------------------------------------------------------------------*/
static inline float res_step(res_state_t *s, float u, float ts, float c2, float tc)
{
    const float y = u * ts - s->u1 * tc + c2 * s->y1 - s->y2;
    s->y2 = s->y1;
    s->y1 = y;
    s->u1 = u;
    return y;
}

static inline void res_reset(res_state_t *s)
{
    s->y1 = 0.0f;  s->y2 = 0.0f;  s->u1 = 0.0f;
}

/*----------------------------------------------------------------------------
 * Lazo de corriente alfa-beta con PR (CTRL 8). Referencias de corriente a
 * partir de P y Q:  i_al = 2/3 (P v_al + Q v_be)/|v|^2,
 *                   i_be = 2/3 (P v_be - Q v_al)/|v|^2
 * (el antiguo tenía mal el signo de Q en i_be y el denominador).
 * Con 4 hilos se controla también la corriente de neutro a 0 con la 4ª rama
 * (signo como en el antiguo: verificar con el sentido de medida de IM_4/8).
 *--------------------------------------------------------------------------*/
CTRL_RAMFUNC
void cc_ab_step(conv_ctx_t *x, const conv_meas_t *m, float p_w, float q_var,
                uint16_t run, conv_duty_t *out)
{
    const ctrl_gains_t *g = &x->cfg.g;
    const float ts = x->ts;
    float den, i_al_ref = 0.0f, i_be_ref = 0.0f, e_al, e_be, e_n;
    float v_al_c, v_be_c, y_al, y_be, y3_al = 0.0f, y3_be = 0.0f, y_n, y3_n = 0.0f;

    den = x->v_al * x->v_al + x->v_be * x->v_be;
    if (den > 100.0f)
    {
        i_al_ref = TWO_THIRDS_F * (p_w * x->v_al + q_var * x->v_be) / den;
        i_be_ref = TWO_THIRDS_F * (p_w * x->v_be - q_var * x->v_al) / den;
    }

    e_al = i_al_ref - x->i_al;
    e_be = i_be_ref - x->i_be;
    e_n  = 0.0f - m->in;

    if (run == 0U)
    {
        res_reset(&x->pr_al);  res_reset(&x->pr_be);  res_reset(&x->pr_n);
        res_reset(&x->pr3_al); res_reset(&x->pr3_be); res_reset(&x->pr3_n);
        y_al = 0.0f;  y_be = 0.0f;  y_n = 0.0f;
    }
    else
    {
        y_al = res_step(&x->pr_al, e_al, ts, x->pr_c1, x->pr_tc1);
        y_be = res_step(&x->pr_be, e_be, ts, x->pr_c1, x->pr_tc1);
        y_n  = res_step(&x->pr_n,  e_n,  ts, x->pr_c1, x->pr_tc1);
        if (g->pr_ki3 != 0.0f)
        {
            y3_al = res_step(&x->pr3_al, e_al, ts, x->pr_c3, x->pr_tc3);
            y3_be = res_step(&x->pr3_be, e_be, ts, x->pr_c3, x->pr_tc3);
            y3_n  = res_step(&x->pr3_n,  e_n,  ts, x->pr_c3, x->pr_tc3);
        }
    }

    v_al_c = x->v_al + g->pr_kp * e_al + g->pr_ki * y_al + g->pr_ki3 * y3_al;
    v_be_c = x->v_be + g->pr_kp * e_be + g->pr_ki * y_be + g->pr_ki3 * y3_be;

    clarke_inv(v_al_c * x->vdc_inv2, v_be_c * x->vdc_inv2, &out->a, &out->b, &out->c);

    out->n = (x->cfg.wires == 4U)
             ? (g->pr_kp * e_n + g->pr_ki * y_n + g->pr_ki3 * y3_n) * x->vdc_inv2
             : 0.0f;
}

/*----------------------------------------------------------------------------
 * CTRL2: lazo de tensión del condensador y, dentro, lazo de corriente (dq).
 *   i_d* = Kvp (vd* - vd) + int - w C vq + id      (corriente que pide el lazo de
 *   i_q* = Kvp (vq* - vq) + int + w C vd + iq       tensión, con desacoplos)
 *   it   = i + corriente del condensador           (lado convertidor, estimada)
 *   v    = v_cond + Kcp (i* - it) + int + desacoplo de w L ;  eta = 2 v / Vdc
 * Usa g.l_conv y g.c_filt, que tienen que ser los del filtro real.
 *--------------------------------------------------------------------------*/
CTRL_RAMFUNC
void vc_dq_step(conv_ctx_t *x, float vd_ref, float vq_ref, float omega,
                uint16_t run, float *eta_d, float *eta_q)
{
    const ctrl_gains_t *g = &x->cfg.g;
    const float L = g->l_conv, C = g->c_filt;
    const float evd = vd_ref - x->vd;
    const float evq = vq_ref - x->vq;
    float id_ref, iq_ref, it_d, it_q;

    id_ref = g->vc_kv_p * evd + x->vc_int_vd - C * omega * x->vq + x->id;
    iq_ref = g->vc_kv_p * evq + x->vc_int_vq + C * omega * x->vd + x->iq;
    it_d   = x->id - C * omega * x->vq;
    it_q   = x->iq + C * omega * x->vd;

    *eta_d = x->vdc_inv2 * (-omega * L * it_q + x->vd + g->vc_kc_p * (id_ref - it_d) + x->vc_int_cd);
    *eta_q = x->vdc_inv2 * ( omega * L * it_d + x->vq + g->vc_kc_p * (iq_ref - it_q) + x->vc_int_cq);

    if (run != 0U)
    {
        x->vc_int_cd = satf(x->vc_int_cd + g->vc_kc_i * (id_ref - it_d) * x->ts, -INT_LIM_V, INT_LIM_V);
        x->vc_int_cq = satf(x->vc_int_cq + g->vc_kc_i * (iq_ref - it_q) * x->ts, -INT_LIM_V, INT_LIM_V);
        x->vc_int_vd = satf(x->vc_int_vd + g->vc_kv_i * evd * x->ts, -INT_LIM_A, INT_LIM_A);
        x->vc_int_vq = satf(x->vc_int_vq + g->vc_kv_i * evq * x->ts, -INT_LIM_A, INT_LIM_A);
    }
    else
    {
        x->vc_int_cd = 0.0f;  x->vc_int_cq = 0.0f;
        x->vc_int_vd = 0.0f;  x->vc_int_vq = 0.0f;
    }
}

/*----------------------------------------------------------------------------
 * STATCOM: PI de la tensión de bus que da la iq de referencia (la tensión de
 * red está en el eje -q, así que iq > 0 absorbe potencia hacia el bus).
 * El antiguo usaba L = 5 mH y K_i_p = 3 en el lazo de corriente; aquí se usa
 * el lazo CTRL1 con cc_l_ff, cc_kp y cc_ki de la configuración.
 *--------------------------------------------------------------------------*/
CTRL_RAMFUNC
float statcom_iq_ref(conv_ctx_t *x, float vdc_ref, float vdc, uint16_t run)
{
    const ctrl_gains_t *g = &x->cfg.g;
    const float e = vdc_ref - vdc;
    const float iq = e * g->st_kp_dc + x->st_int;

    if (run != 0U)
    {
        x->st_int = satf(x->st_int + g->st_ki_dc * e * x->ts, -INT_LIM_A, INT_LIM_A);
    }
    else
    {
        x->st_int = 0.0f;
    }
    return iq;
}
