/*============================================================================
 *  app_config.c  -  Valores por defecto de la configuración (g_cfg)
 *
 *  Ganancias tomadas del código antiguo (GFORMERS/dsp_hysgrid, type_structs.h
 *  y CTRLx.c). Se pasan de double a float y, donde el antiguo usaba
 *  constantes "mágicas", se escriben en función de las bases.
 *
 *  Dónde tocar cada cosa:
 *   - un valor igual en todos los modos ........ gains_default()
 *   - un valor propio de un modo ............... cfg_vsg_mode_defaults()
 *   - límites de protección comunes ............ limits_default()
 *   - filtro y corriente máxima de cada equipo . el #if (DEVICE == ...) de abajo
 *   - modo, hilos, lazos y equipo .............. app_config.h
 *  El significado y las unidades de cada campo están en app_config.h.
 *===========================================================================*/
#include "app_config.h"

/* En C28x la variable va a RAM normal; CPU1 la copia (conv[1]) a CPU2 por
 * MSGRAM cada vez que cambia g_cfg.seq.                                      */
volatile app_cfg_t g_cfg;

/* Parámetros del filtro por equipo (antes: #if DEVICE en CTRL2.c) */
#if (DEVICE == DEV_TYPHOON)
#define L_CONV_DEFAULT      1.25e-3f
#define C_FILT_DEFAULT      4.0e-6f
/* Por debajo del fondo de escala de la medida (37.5 A) y del trip HW (35 A) */
#define LIM_IPK_DEFAULT     34.0f
#else
#define L_CONV_DEFAULT      2.5e-3f
#define C_FILT_DEFAULT      1.0e-6f
#define LIM_IPK_DEFAULT     34.0f   /* antes 40 A: fuera del rango del ADC    */
#endif

static void gains_default(ctrl_gains_t *g)
{
    g->l_conv        = L_CONV_DEFAULT;
    g->c_filt        = C_FILT_DEFAULT;

    /* PLL: omega = 1.8*vd + 717.13*int(vd) ; filtro de omega de 200 rad/s */
    g->pll_kp        = 1.8f;
    g->pll_ki        = 717.1314741f;
    g->pll_lpf       = 0.01f;

    /* CTRL1 (CTRL1.c, MODULATION 0) */
    g->cc_kp         = 6.0f;
    g->cc_ki         = 320.0f;
    g->cc_l_ff       = 2.5e-3f;

    /* alfa-beta PR */
    g->pr_kp         = 7.5f;
    g->pr_ki         = 640.0f;
    g->pr_ki3        = 0.0f;        /* antes K_r3_i = 160 con CTRL_H = 1     */

    /* CTRL2 */
    g->vc_kv_p       = 0.06f;
    g->vc_kv_i       = 0.1f;
    g->vc_kc_p       = 16.0f;
    g->vc_kc_i       = 0.1f;

    /* PI-VSG / swing (valores comunes; los dependientes del modo en
     * cfg_vsg_mode_defaults)                                                */
    /* Con ki_p = 0.1 y omega en pu, la inercia equivale a H = 1/(2 ki_p) = 5 s */
    g->vsg_kp_p      = 0.0159f;
    g->vsg_ki_p      = 0.1f;
    g->vsg_kp_q      = 0.1f;
    g->vsg_ki_q      = 10.0f;
    g->vsg_rv        = 0.0f;
    g->vsg_xv        = 0.5f;
    g->vsg_e0        = 325.2691193f;
    g->sw_j_inv      = 2.03f;
    g->sw_d_p        = 12.15f;

    /* STATCOM */
    g->st_kp_dc      = 0.15f;
    g->st_ki_dc      = 1.5f;

    /* PFR: R = 0.05 pu -> 20 pu P / pu f ; PVC: 330 var/V -> 3.795 pu/pu   */
    g->pfr_db        = 0.0006f;
    g->pfr_k         = 20.0f;
    g->pvc_db        = 0.02f;
    g->pvc_k         = 3.795f;

    g->ramp_p_pu_s   = 1.0f;
    g->ramp_q_pu_s   = 1.0f;
    g->ramp_v_pu_s   = 1.0f;

    g->eta_max       = 0.99f;
}

/* Límites (antes V_h_min/max, V_pk_min/max, I_pk_max, omega_min/max).
 * Los antiguos V_pk_* estaban en V^2 (32400 = 180^2, 65000 = 255^2).        */
static void limits_default(ctrl_gains_t *g)
{
    g->lim_vdc_min   = 680.0f;
    g->lim_vdc_max   = 770.0f;
    g->lim_vrms_min  = 180.0f;
    g->lim_vrms_max  = 255.0f;
    g->lim_ipk_max   = LIM_IPK_DEFAULT;
    g->lim_omega_min = 200.0f;
    g->lim_omega_max = 450.0f;
}

/* Parámetros que en el código antiguo dependían de CTRL. En S_* las unidades de
 * Kq son V/var y las de Rv y Xv, ohmios; en PI_VSG_* todo va en pu.          */
void cfg_vsg_mode_defaults(ctrl_gains_t *g, uint32_t mode)
{
    limits_default(g);
    switch (mode)
    {
    case CTRL_S_OL:
    case CTRL_S_CC:
        g->vsg_xv = 4.0f;   g->vsg_rv = 0.0f;
        g->vsg_kp_q = 0.001626345597f;  g->vsg_ki_q = 0.1626345597f;
        break;
    case CTRL_S_VC:
        g->vsg_xv = 0.2f;   g->vsg_rv = 0.0f;
        g->vsg_kp_q = 0.001626345597f;  g->vsg_ki_q = 0.1626345597f;
        break;
    case CTRL_PI_VSG_VC:
        g->vsg_xv = 0.025f; g->vsg_rv = 0.0f;
        g->vsg_kp_q = 0.1f; g->vsg_ki_q = 10.0f;
        break;
    case CTRL_STATCOM:
        g->lim_vdc_min = 500.0f;
        break;
    case CTRL_VC_DQ:        /* se probaba con un bus de 200 V */
        g->lim_vdc_min = 180.0f;  g->lim_vdc_max = 220.0f;
        g->lim_vrms_max = 120.0f; /* antes V_pk_max = 14400 = 120^2           */
        break;
    default:
        g->vsg_xv = 0.5f;   g->vsg_rv = 0.0f;
        g->vsg_kp_q = 0.1f; g->vsg_ki_q = 10.0f;
        break;
    }
}

/* Configuración de partida. La llama CPU1 al arrancar; CPU2 recibe la suya por
 * MSGRAM (g_ipc_c1_c2), así que sólo hay que cambiarla aquí.                 */
void cfg_load_defaults(void)
{
    uint16_t k;
    app_cfg_t *c = (app_cfg_t *)&g_cfg;

    c->device         = DEVICE;
    c->conv_mask      = CONV_MASK_DEFAULT;
    c->can_timeout_ms = 500U;

    for (k = 0U; k < 2U; k++)
    {
        c->conv[k].ctrl_mode  = (k == 0U) ? CONV1_CTRL_DEFAULT : CONV2_CTRL_DEFAULT;
        c->conv[k].wires      = CONV_WIRES_DEFAULT;
        c->conv[k].modulation = MODULATION_DEFAULT;
        c->conv[k].pfr_en     = PFR_DEFAULT;
        c->conv[k].pvc_en     = PVC_DEFAULT;
        c->conv[k].bstart_en  = BLACK_START_DEFAULT;
        c->conv[k].fsm_bypass = FSM_BYPASS_DEFAULT;
        gains_default(&c->conv[k].g);
        cfg_vsg_mode_defaults(&c->conv[k].g, c->conv[k].ctrl_mode);
    }
    c->seq = 1U;
}

/* Da por buenos los cambios hechos en g_cfg: la tarea de 1 ms de CPU1 ve el nuevo
 * seq, aplica conv[0] a su control y manda conv[1] a CPU2.                   */
void cfg_commit(void)
{
    g_cfg.seq++;
}
