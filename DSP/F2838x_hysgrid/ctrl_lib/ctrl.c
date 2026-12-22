/*============================================================================
 *  ctrl.c  -  Selección del controlador y paso de control
 *
 *  Sustituye a la cadena de #if CTRL == ... del antiguo main.c: el modo se
 *  elige en tiempo de ejecución (g_cfg.conv[k].ctrl_mode) y cada
 *  convertidor tiene su propio contexto (sin variables static).
 *===========================================================================*/
#include <string.h>
#include "ctrl.h"
#include "ctrl_math.h"

static uint16_t is_vsg_mode(uint32_t m)
{
    return (uint16_t)((m == CTRL_PI_VSG_CC) || (m == CTRL_PI_VSG_VC) ||
                      (m == CTRL_PI_VSG_OL) || (m == CTRL_S_OL) ||
                      (m == CTRL_S_VC)      || (m == CTRL_S_CC));
}

uint16_t ctrl_mode_supported(uint32_t mode)
{
    switch (mode)
    {
    case CTRL_NONE:      case CTRL_OPEN_LOOP: case CTRL_CC_DQ:
    case CTRL_CC_PQ:     case CTRL_PI_VSG_CC: case CTRL_CC_AB:
    case CTRL_VC_DQ:     case CTRL_STATCOM:   case CTRL_S_OL:
    case CTRL_S_VC:      case CTRL_S_CC:      case CTRL_PI_VSG_VC:
    case CTRL_PI_VSG_OL:
        return 1U;
    default:            /* 5, 6, 7: DC/DC, no existe en esta placa */
        return 0U;
    }
}

static void res_coefs(float w, float ts, float *c2, float *tc)
{
    float c = cosf(w * ts);
    *c2 = 2.0f * c;
    *tc = ts * c;
}

void ctrl_reset_states(conv_ctx_t *x)
{
    const uint32_t mode = x->cfg.ctrl_mode;

    x->cc_int_d = 0.0f;   x->cc_int_q = 0.0f;
    x->vc_int_vd = 0.0f;  x->vc_int_vq = 0.0f;
    x->vc_int_cd = 0.0f;  x->vc_int_cq = 0.0f;

    x->vsg_int1 = ((mode == CTRL_S_OL) || (mode == CTRL_S_VC) || (mode == CTRL_S_CC))
                  ? x->omega_b : 0.0f;
    x->vsg_int3 = 0.0f;
    x->vsg_id_ref_f = 0.0f;
    x->vsg_iq_ref_f = 0.0f;

    memset(&x->pr_al,  0, sizeof(res_state_t));
    memset(&x->pr_be,  0, sizeof(res_state_t));
    memset(&x->pr_n,   0, sizeof(res_state_t));
    memset(&x->pr3_al, 0, sizeof(res_state_t));
    memset(&x->pr3_be, 0, sizeof(res_state_t));
    memset(&x->pr3_n,  0, sizeof(res_state_t));

    x->st_int  = 0.0f;
    x->p_ref_r = 0.0f;
    x->q_ref_r = 0.0f;
}

void ctrl_init(conv_ctx_t *x, const conv_cfg_t *cfg, float ts)
{
    memset(x, 0, sizeof(conv_ctx_t));
    x->cfg     = *cfg;
    x->ts      = ts;
    x->omega_b = M_2PI_F * F_BASE_HZ;
    x->i_base  = S_BASE_VA / (1.5f * V_BASE_PK);
    x->rms_len = (uint16_t)(1.0f / (F_BASE_HZ * ts) + 0.5f);

    res_coefs(x->omega_b,        ts, &x->pr_c1, &x->pr_tc1);
    res_coefs(3.0f * x->omega_b, ts, &x->pr_c3, &x->pr_tc3);

    /* La PLL arranca en 50 Hz (el antiguo arrancaba en 0 rad/s) */
    x->pll_int     = x->omega_b;
    x->pll_omega   = x->omega_b;
    x->pll_omega_f = x->omega_b;
    x->vsg_omega   = x->omega_b;
    x->vsg_omega_f = x->omega_b;
    x->vsg_sin     = 0.0f;
    x->vsg_cos     = 1.0f;
    x->pvc_vf      = V_BASE_PK * 0.707106781f;
    x->bs_k        = 1.0f;

    ctrl_reset_states(x);
}

uint16_t ctrl_set_cfg(conv_ctx_t *x, const conv_cfg_t *cfg, uint16_t running)
{
    uint16_t refused = 0U;
    uint16_t mode_change = (uint16_t)((cfg->ctrl_mode != x->cfg.ctrl_mode) ||
                                      (cfg->wires     != x->cfg.wires));

    /* Las ganancias y límites se aplican siempre */
    x->cfg.g          = cfg->g;
    x->cfg.modulation = cfg->modulation;
    x->cfg.pfr_en     = cfg->pfr_en;
    x->cfg.pvc_en     = cfg->pvc_en;
    x->cfg.bstart_en  = cfg->bstart_en;
    x->cfg.fsm_bypass = cfg->fsm_bypass;

    if (mode_change != 0U)
    {
        if (running != 0U)
        {
            refused = 1U;
        }
        else
        {
            x->cfg.ctrl_mode = cfg->ctrl_mode;
            x->cfg.wires     = cfg->wires;
            ctrl_reset_states(x);
        }
    }
    return refused;
}

/*----------------------------------------------------------------------------
 * Arranque en isla. Con el convertidor parado se mira si la barra está muerta;
 * si lo está, la tensión interna parte de 0 y sube en rampa al dar marcha.
 * Mientras bs_active = 1 no actúan los lazos de Q ni la protección de
 * subtensión; la de sobrecorriente, sí. Con tensión en el PCC, bs_k = 1 y el
 * arranque es el de siempre.
 *--------------------------------------------------------------------------*/
#define BS_V_DEAD_PU    0.1f        /* por debajo, barra muerta                */
#define BS_T_SETTLE     0.1f        /* s de espera al acabar la rampa          */

CTRL_RAMFUNC
static void black_start_step(conv_ctx_t *x, uint16_t run)
{
    /* 4 y 14 no: su corriente virtual es inestable en isla con carga resistiva */
    const uint32_t mode = x->cfg.ctrl_mode;
    const uint16_t vform = (uint16_t)((mode == CTRL_S_OL) || (mode == CTRL_S_VC) ||
                                      (mode == CTRL_PI_VSG_VC) || (mode == CTRL_PI_VSG_OL));
    const float vpk = BS_V_DEAD_PU * V_BASE_PK, vrms = 0.707106781f * vpk;

    if (run == 0U)
    {
        x->bs_active = (uint16_t)((vform != 0U) && (x->cfg.bstart_en != 0U) &&
            ((x->v_al * x->v_al + x->v_be * x->v_be) < (vpk * vpk)) &&
            (x->mon.vrms[0] < vrms) && (x->mon.vrms[1] < vrms) && (x->mon.vrms[2] < vrms));
        x->bs_k = (x->bs_active != 0U) ? 0.0f : 1.0f;
        x->bs_t = 0.0f;
    }
    else if (x->bs_active != 0U)
    {
        x->bs_k = ramp_to(x->bs_k, 1.0f, x->cfg.g.ramp_v_pu_s * x->ts);
        if (x->bs_k >= 1.0f)
        {
            x->bs_t += x->ts;
            if (x->bs_t >= BS_T_SETTLE) { x->bs_active = 0U; }
        }
    }
    else
    {
        x->bs_k = 1.0f;
    }
}

/* Modulación: inyección de secuencia cero min-max (equivale a SVPWM) */
static void zero_seq_injection(conv_duty_t *d)
{
    float mx = d->a, mn = d->a, z;
    if (d->b > mx) { mx = d->b; }
    if (d->c > mx) { mx = d->c; }
    if (d->b < mn) { mn = d->b; }
    if (d->c < mn) { mn = d->c; }
    z = -0.5f * (mx + mn);
    d->a += z;  d->b += z;  d->c += z;
}

CTRL_RAMFUNC
uint16_t ctrl_step(conv_ctx_t *x, const conv_meas_t *m,
                   const conv_refs_t *r, conv_duty_t *out)
{
    const ctrl_gains_t *g = &x->cfg.g;
    const uint32_t mode   = x->cfg.ctrl_mode;
    const uint16_t run    = r->run;
    const uint16_t vsg    = is_vsg_mode(mode);
    uint16_t use_dq = 1U;
    uint16_t fault;
    float eta_d = 0.0f, eta_q = 0.0f;
    float id_ref, iq_ref, p_ref, p_tot, q_tot, omega_meas, vrms_avg;
    float al, be;
    vsg_out_t vo;

    out->a = 0.0f;  out->b = 0.0f;  out->c = 0.0f;  out->n = 0.0f;
    memset(&vo, 0, sizeof(vo));

    /* 1. Transformadas de Clarke */
    clarke(m->va, m->vb, m->vc, &x->v_al, &x->v_be);
    clarke(m->ia, m->ib, m->ic, &x->i_al, &x->i_be);
    x->vdc_inv2 = (m->vdc > 10.0f) ? (2.0f / m->vdc) : 0.0f;

    /* 2. Referencia angular: PLL (seguimiento de red) o ángulo del VSG del
     *    ciclo anterior (formación de red), y transformada de Park.        */
    pll_step(x, run, vsg);

    /* 3. RMS y potencias para monitorización y protección */
    meas_update(x, m);

    black_start_step(x, run);

    /* 4. Consignas con rampa y lazos externos P-f / Q-V */
    p_ref = (r->enable_p_ref != 0U) ? r->p_ref_pu : 0.0f;
    x->p_ref_r = ramp_to(x->p_ref_r, p_ref,      g->ramp_p_pu_s * x->ts);
    x->q_ref_r = ramp_to(x->q_ref_r, r->q_ref_pu, g->ramp_q_pu_s * x->ts);

    omega_meas = (vsg != 0U) ? x->vsg_omega_f : x->pll_omega_f;
    x->mon.omega = omega_meas;
    vrms_avg   = (x->mon.vrms[0] + x->mon.vrms[1] + x->mon.vrms[2]) * ONE_THIRD_F;
    x->mon.p_pfr_pu = (x->cfg.pfr_en != 0U) ? pfr_step(x, omega_meas) : 0.0f;
    x->mon.q_pvc_pu = (x->cfg.pvc_en != 0U) ? pvc_step(x, vrms_avg)   : 0.0f;
    p_tot = x->p_ref_r + x->mon.p_pfr_pu;
    if (x->bs_active != 0U) { x->mon.q_pvc_pu = 0.0f; }
    q_tot = x->q_ref_r + x->mon.q_pvc_pu;

    /* 5. Controlador */
    switch (mode)
    {
    case CTRL_OPEN_LOOP:
        open_loop_step(x, r->eta_ol, out);
        use_dq = 0U;
        break;

    case CTRL_CC_DQ:
        cc_dq_step(x, r->id_ref, r->iq_ref, x->pll_omega_f, g->cc_l_ff,
                   g->cc_kp, g->cc_ki, run, &eta_d, &eta_q);
        break;

    case CTRL_CC_PQ:
        pq_to_idq(p_tot * S_BASE_VA, q_tot * S_BASE_VA, x->vd, x->vq, &id_ref, &iq_ref);
        cc_dq_step(x, id_ref, iq_ref, x->pll_omega_f, g->cc_l_ff,
                   g->cc_kp, g->cc_ki, run, &eta_d, &eta_q);
        break;

    case CTRL_CC_AB:
        cc_ab_step(x, m, p_tot * S_BASE_VA, q_tot * S_BASE_VA, run, out);
        use_dq = 0U;
        break;

    case CTRL_VC_DQ:
        vc_dq_step(x, r->vd_ref, r->vq_ref, x->pll_omega_f, run, &eta_d, &eta_q);
        break;

    case CTRL_STATCOM:
        iq_ref = statcom_iq_ref(x, r->vdc_ref, m->vdc, run);
        cc_dq_step(x, r->id_ref, iq_ref, x->pll_omega_f, g->cc_l_ff,
                   g->cc_kp, g->cc_ki, run, &eta_d, &eta_q);
        break;

    case CTRL_PI_VSG_CC:
    case CTRL_PI_VSG_VC:
    case CTRL_PI_VSG_OL:
    case CTRL_S_OL:
    case CTRL_S_VC:
    case CTRL_S_CC:
        if ((mode == CTRL_PI_VSG_CC) || (mode == CTRL_PI_VSG_VC) || (mode == CTRL_PI_VSG_OL))
        {
            pi_vsg_step(x, p_tot, q_tot, run, &vo);
        }
        else
        {
            swing_step(x, p_tot * S_BASE_VA, q_tot * S_BASE_VA, run, &vo);
        }

        if ((mode == CTRL_PI_VSG_CC) || (mode == CTRL_S_CC))
        {
            cc_dq_step(x, vo.id_ref, vo.iq_ref, vo.omega, g->cc_l_ff,
                       g->cc_kp, g->cc_ki, run, &eta_d, &eta_q);
        }
        else if ((mode == CTRL_PI_VSG_VC) || (mode == CTRL_S_VC))
        {
            vc_dq_step(x, vo.vd_ref, vo.vq_ref, vo.omega, run, &eta_d, &eta_q);
        }
        else    /* lazo abierto: e_d = 0, e_q = tensión interna */
        {
            eta_d = 0.0f;
            eta_q = vo.e_q * x->vdc_inv2;
        }
        break;

    case CTRL_NONE:
    default:
        use_dq = 0U;
        break;
    }

    if (use_dq != 0U)
    {
        park_inv(eta_d, eta_q, x->sin_t, x->cos_t, &al, &be);
        clarke_inv(al, be, &out->a, &out->b, &out->c);
    }

    if ((x->cfg.modulation == 1U) && (x->cfg.wires == 3U))
    {
        zero_seq_injection(out);
    }

    out->a = satf(out->a, -g->eta_max, g->eta_max);
    out->b = satf(out->b, -g->eta_max, g->eta_max);
    out->c = satf(out->c, -g->eta_max, g->eta_max);
    out->n = (x->cfg.wires == 4U) ? satf(out->n, -g->eta_max, g->eta_max) : 0.0f;

    /* 6. Protección por software (2ª capa) */
    fault = (ctrl_mode_supported(mode) != 0U) ? protect_check(x, m, run) : FAULT_CONFIG;

    /* 7. Monitorización */
    x->mon.theta = (vsg != 0U) ? x->vsg_theta : x->pll_theta;
    x->mon.vd = x->vd;  x->mon.vq = x->vq;
    x->mon.id = x->id;  x->mon.iq = x->iq;
    x->mon.p  = x->p_f; x->mon.q  = x->q_f;
    x->mon.fault = fault;
    x->mon.ready = (uint16_t)(fault == FAULT_NONE);

    return fault;
}
