/*============================================================================
 *  ctrl_sync.c  -  PLL, medidas (RMS, potencia) y protección por software
 *
 *  Origen: PLL_Park_transformations.c, calculations.c, State_machine.c
 *===========================================================================*/
#include "ctrl.h"
#include "ctrl_math.h"

#define POWER_LPF_K     0.001f      /* filtro de P y Q (tau ~ 50 ms a 20 kHz) */
#define PLL_V_MIN       (0.1f * V_BASE_PK)  /* sin tensión: la PLL espera a 50 Hz */
#define VSG_OMEGA_LPF_K 0.005f      /* filtro de omega del VSG (tau ~ 10 ms)  */

/*----------------------------------------------------------------------------
 * PLL SRF: omega = kp*vd + ki*int(vd). Engancha con la tensión en el eje -q
 * (vd = 0, vq = -V), igual que el código antiguo y que la e_q = -E0 del VSG.
 *
 * En los modos VSG el ángulo lo da el propio VSG (ciclo anterior) y la
 * "PLL" sólo estima la frecuencia de red para sincronizar antes de dar
 * marcha. Con el convertidor en marcha el integrador se fija en omega_b
 * (el antiguo lo ponía a 0; así la estimación sigue siendo útil al parar).
 *
 * Con menos de PLL_V_MIN en el PCC (arranque en isla, hueco total) no hay a qué
 * engancharse: la entrada se anula y el integrador vuelve a omega_b. Sin esto
 * integraba el ruido y el offset de la medida, omega derivaba (se midieron
 * -12 rad/s) y la protección de frecuencia impedía el arranque en isla.
 *--------------------------------------------------------------------------*/
CTRL_RAMFUNC
void pll_step(conv_ctx_t *x, uint16_t run, uint16_t vsg_mode)
{
    const ctrl_gains_t *g = &x->cfg.g;
    float omega, e;

    if (vsg_mode != 0U)
    {
        x->sin_t = x->vsg_sin;
        x->cos_t = x->vsg_cos;
    }
    else
    {
        x->sin_t = sinf(x->pll_theta);
        x->cos_t = cosf(x->pll_theta);
    }

    park(x->v_al, x->v_be, x->sin_t, x->cos_t, &x->vd, &x->vq);
    park(x->i_al, x->i_be, x->sin_t, x->cos_t, &x->id, &x->iq);

    e = x->vd;
    if ((x->v_al * x->v_al + x->v_be * x->v_be) < (PLL_V_MIN * PLL_V_MIN))
    {
        e = 0.0f;
        x->pll_int = x->omega_b;
    }

    if (vsg_mode != 0U)
    {
        x->pll_omega = g->pll_kp * e + x->pll_int;
        if (run != 0U)
        {
            x->pll_int = x->omega_b;
        }
        else
        {
            x->pll_int += g->pll_ki * e * x->ts;
        }
        x->pll_omega_f = x->pll_omega;
        x->pll_theta   = x->vsg_theta;
    }
    else
    {
        if (x->cfg.ctrl_mode == CTRL_VC_DQ)
        {
            omega = x->omega_b;         /* CTRL 10: frecuencia fija        */
        }
        else
        {
            omega = g->pll_kp * e + x->pll_int;
            x->pll_int += g->pll_ki * e * x->ts;
        }
        x->pll_omega    = omega;
        x->pll_omega_f += g->pll_lpf * (omega - x->pll_omega_f);
        x->pll_theta    = wrap_2pi(x->pll_theta + omega * x->ts);
    }
}

/*----------------------------------------------------------------------------
 * RMS por fase en una ventana de un ciclo de la fundamental y potencias
 * filtradas: p = 1.5(vd id + vq iq), q = 1.5(vq id - vd iq).
 *--------------------------------------------------------------------------*/
CTRL_RAMFUNC
void meas_update(conv_ctx_t *x, const conv_meas_t *m)
{
    float p, q, inv;
    uint16_t k;

    x->rms_acc_v[0] += m->va * m->va;
    x->rms_acc_v[1] += m->vb * m->vb;
    x->rms_acc_v[2] += m->vc * m->vc;
    x->rms_acc_i[0] += m->ia * m->ia;
    x->rms_acc_i[1] += m->ib * m->ib;
    x->rms_acc_i[2] += m->ic * m->ic;

    if (++x->rms_n >= x->rms_len)
    {
        inv = 1.0f / (float)x->rms_len;
        for (k = 0U; k < 3U; k++)
        {
            x->mon.vrms[k] = sqrtf(x->rms_acc_v[k] * inv);
            x->mon.irms[k] = sqrtf(x->rms_acc_i[k] * inv);
            x->rms_acc_v[k] = 0.0f;
            x->rms_acc_i[k] = 0.0f;
        }
        x->rms_n = 0U;
    }

    p = 1.5f * (x->vd * x->id + x->vq * x->iq);
    q = 1.5f * (x->vq * x->id - x->vd * x->iq);
    x->p_f += POWER_LPF_K * (p - x->p_f);
    x->q_f += POWER_LPF_K * (q - x->q_f);
}

/*----------------------------------------------------------------------------
 * Protección por software (antes state_mach). Devuelve el primer fallo
 * encontrado, en el mismo orden que el código antiguo. No enclava: lo hace
 * la FSM, que con el convertidor parado lo usa como "permiso de arranque"
 * y en marcha como disparo. Excepciones según el modo:
 *   - 1 (lazo abierto) y 10 (VC_DQ): sin tensión mínima ni frecuencia.
 *   - arranque en isla (bs_active): sin tensión mínima hasta acabar la rampa.
 *--------------------------------------------------------------------------*/
CTRL_RAMFUNC
uint16_t protect_check(conv_ctx_t *x, const conv_meas_t *m, uint16_t run)
{
    const ctrl_gains_t *g = &x->cfg.g;
    const uint32_t mode = x->cfg.ctrl_mode;
    const float ipk = g->lim_ipk_max;
    float omega;
    uint16_t k;

    (void)run;

    if (m->vdc < g->lim_vdc_min)        { return FAULT_DC_UNDERVOLT; }
    if (m->vdc > g->lim_vdc_max)        { return FAULT_DC_OVERVOLT; }

    if ((fabsf(m->ia) > ipk) || (fabsf(m->ib) > ipk) || (fabsf(m->ic) > ipk) ||
        ((x->cfg.wires == 4U) && (fabsf(m->in) > ipk)))
    {
        return FAULT_OVERCURRENT;
    }

    if (x->bs_active != 0U)
    {
        /* Arranque en isla: sin mínimo de tensión hasta acabar la rampa. Un
         * PI-VSG sin P-f no tiene frecuencia de equilibrio en isla.          */
        if ((x->cfg.pfr_en == 0U) &&
            ((mode == CTRL_PI_VSG_VC) || (mode == CTRL_PI_VSG_OL)))
        {
            return FAULT_CONFIG;
        }
    }
    else if ((mode != CTRL_VC_DQ) && (mode != CTRL_OPEN_LOOP) && (g->lim_vrms_min > 0.0f))
    {
        for (k = 0U; k < 3U; k++)
        {
            if (x->mon.vrms[k] < g->lim_vrms_min) { return FAULT_AC_UNDERVOLT; }
        }
    }
    for (k = 0U; k < 3U; k++)
    {
        if (x->mon.vrms[k] > g->lim_vrms_max)     { return FAULT_AC_OVERVOLT; }
    }

    if ((mode != CTRL_OPEN_LOOP) && (mode != CTRL_VC_DQ))
    {
        omega = x->mon.omega;
        if (omega < g->lim_omega_min)    { return FAULT_UNDERFREQ; }
        if (omega > g->lim_omega_max)    { return FAULT_OVERFREQ; }
    }

    return FAULT_NONE;
}

/* Usado por pi_vsg_step / swing_step para la frecuencia filtrada */
CTRL_RAMFUNC
void vsg_omega_filter(conv_ctx_t *x)
{
    x->vsg_omega_f += VSG_OMEGA_LPF_K * (x->vsg_omega - x->vsg_omega_f);
}
