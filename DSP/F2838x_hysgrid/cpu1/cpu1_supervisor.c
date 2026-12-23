/*============================================================================
 *  cpu1_supervisor.c  -  FSM del armario (1 kHz, bucle de fondo de CPU1)
 *
 *  - Recoge las órdenes (CAN vía CM, o el modo local desde CCS).
 *  - Calcula la orden de cada convertidor (enable / run / reset) y los
 *    fallos externos (seta, pérdida de comunicaciones, CPU2 caída).
 *  - Pone los enables y resets de los drivers según el estado de cada FSM.
 *  - Propaga los cambios de g_cfg a CPU1 (conv.1) y CPU2 (conv.2).
 *  - LEDs, watchdog externo y publicación de estado para el CM.
 *===========================================================================*/
#include "driverlib.h"
#include "board_pins.h"
#include "cpu1.h"

#define CPU2_DEAD_MS        50UL    /* sin latido de CPU2 -> FAULT_IPC         */
#define DRV_RESET_PULSE_MS  10U

/*--- Modo local (depuración desde CCS, sin maestro CAN) ----------------------
 * g_local_enable = 1 hace que se ignoren las órdenes del CM y se usen las de
 * g_local. Ejemplo en el Expressions de CCS:
 *    g_local.mode_req[0] = 3        CC_PQ en el conv.1 (con él parado)
 *    g_local.p_ref_pu[0] = 0.2
 *    g_local.flags = 0x01           habilitar -> READY
 *    g_local.flags = 0x13           marcha (0x01 | 0x02) con consigna de P (0x10)
 *    g_local.flags = 0x01           parar
 *    g_local.flags = 0x40, 0x01     rearmar tras un fallo y volver a READY
 * En modo local no hay vigilancia de comunicaciones.
 *--------------------------------------------------------------------------*/
volatile uint16_t    g_local_enable = 0U;
volatile ipc_cm_c1_t g_local;

/* Estado visible desde CCS */
volatile uint16_t g_estop;
volatile uint16_t g_comm_timeout;
volatile uint16_t g_cpu2_dead;
volatile uint16_t g_din;
volatile uint16_t g_drv_faults;

extern volatile uint16_t g_tick_1ms;

static uint32_t s_ms;               /* ms desde el arranque                    */
static uint32_t s_cfg_seq_seen;     /* último g_cfg.seq repartido              */
static uint32_t s_cm_seq_seen;      /* última consigna del CM vista ...        */
static uint32_t s_cm_last_rx_ms;    /* ... y cuándo                            */
static uint32_t s_c2_hb_last;       /* último latido de CPU2 visto ...         */
static uint32_t s_c2_hb_ms;         /* ... y cuándo                            */
static uint16_t s_reset_ms[2];      /* ms que quedan del pulso de reset        */

void supervisor_init(void)
{
    uint16_t k;
    for (k = 0U; k < 2U; k++)
    {
        g_order[k].cmd       = 0U;
        g_order[k].ext_fault = FAULT_NONE;
    }
    g_ipc_c1_c2.cfg     = g_cfg.conv[1];
    g_ipc_c1_c2.cfg_seq = g_cfg.seq;
    s_cfg_seq_seen      = g_cfg.seq;
    s_cm_seq_seen       = g_ipc_cm_c1.seq;
}

/* Traduce las órdenes recibidas (bits CMF_xxx y consignas) a la orden de cada
 * convertidor. Aquí se reparte también una consigna nueva.                  */
static void build_orders(const volatile ipc_cm_c1_t *src)
{
    uint16_t k, cmd;
    const uint32_t f = src->flags;
    uint16_t ext;

    for (k = 0U; k < 2U; k++)
    {
        cmd = 0U;
        if (((f & CMF_START_FSM) != 0UL) && ((g_cfg.conv_mask & (1UL << k)) != 0UL))
        {
            cmd |= CMD_ENABLE;
        }
        if ((f & ((k == 0U) ? CMF_START_AC1 : CMF_START_AC2)) != 0UL)
        {
            cmd |= CMD_RUN;
        }
        if ((f & CMF_RESET) != 0UL)
        {
            cmd |= CMD_RESET;
        }

        ext = FAULT_NONE;
        if (g_estop != 0U)                         { ext = FAULT_ESTOP; }
        else if (g_comm_timeout != 0U)             { ext = FAULT_COMM_TIMEOUT; }
        else if ((k == 1U) && (g_cpu2_dead != 0U)) { ext = FAULT_IPC; }
        else                                       { /* sin fallo externo */ }

        g_order[k].refs.enable_p_ref = (uint16_t)((f & CMF_ENABLE_P_REF) != 0UL);
        g_order[k].refs.sync         = (uint16_t)((f & CMF_SYNC) != 0UL);
        g_order[k].refs.p_ref_pu     = src->p_ref_pu[k];
        g_order[k].refs.q_ref_pu     = src->q_ref_pu[k];
        g_order[k].refs.id_ref       = src->id_ref[k];
        g_order[k].refs.iq_ref       = src->iq_ref[k];
        g_order[k].refs.vd_ref       = src->vd_ref[k];
        g_order[k].refs.vq_ref       = src->vq_ref[k];
        g_order[k].refs.vdc_ref      = src->vdc_ref;
        g_order[k].refs.eta_ol       = src->eta_ol;
        g_order[k].ext_fault         = ext;
        g_order[k].cmd               = cmd;
    }
}

/* Cambio de controlador pedido por CAN, Ethernet o g_local: sólo con el convertidor
 * parado. Recarga los parámetros propios del modo, así que pisa los que se hayan
 * retocado a mano (Xv, Kq y límites). mode_req = 0 deja el modo como está. Mientras
 * el maestro pida un modo, escribir otro en g_cfg.ctrl_mode no sirve de nada. */
static void apply_mode_requests(const volatile ipc_cm_c1_t *src)
{
    uint16_t k, st;
    uint32_t m;
    for (k = 0U; k < 2U; k++)
    {
        m  = src->mode_req[k];
        st = (k == 0U) ? g_fsm1.state : g_ipc_c2_c1.state;
        if ((m != 0UL) && (m != g_cfg.conv[k].ctrl_mode) &&
            (ctrl_mode_supported(m) != 0U) && (st != CS_RUN))
        {
            g_cfg.conv[k].ctrl_mode = m;
            cfg_vsg_mode_defaults((ctrl_gains_t *)&g_cfg.conv[k].g, m);
            cfg_commit();
        }
    }
}

/* Enable de las ramas (en READY y RUN) y pulso de reset de los drivers */
static void drivers_update(void)
{
    /* Si CPU2 no responde, su estado en MSGRAM no es fiable: drivers a 0 */
    const uint16_t st[2] = { g_fsm1.state,
                             (g_cpu2_dead != 0U) ? CS_FAULT : g_ipc_c2_c1.state };
    uint16_t k, on;

    for (k = 0U; k < 2U; k++)
    {
        on = (uint16_t)((st[k] == CS_READY) || (st[k] == CS_RUN));
        board_set_leg_enable(k, on, g_cfg.conv[k].wires);

        /* Pulso de reset a los drivers al pedir rearme en FAULT */
        if ((st[k] == CS_FAULT) && ((g_order[k].cmd & CMD_RESET) != 0U) && (s_reset_ms[k] == 0U))
        {
            s_reset_ms[k] = DRV_RESET_PULSE_MS;
        }
        board_pulse_leg_reset(k, (uint16_t)(s_reset_ms[k] != 0U));
        if (s_reset_ms[k] != 0U)
        {
            s_reset_ms[k]--;
        }
    }
}

/* Estado y medidas para el CM, que los manda por CAN y por Ethernet */
static void publish_to_cm(void)
{
    volatile ipc_c1_cm_t *o = &g_ipc_c1_cm;
    uint16_t k;

    o->device            = DEVICE;
    o->conv_mask         = g_cfg.conv_mask;
    o->conv_state[0]     = g_fsm1.state;
    /* Con CPU2 caída sus datos de MSGRAM son viejos: se informa de FAULT (IPC) */
    o->conv_state[1]     = (g_cpu2_dead != 0U) ? CS_FAULT  : g_ipc_c2_c1.state;
    o->conv_fault[0]     = g_fsm1.fault;
    o->conv_fault[1]     = (g_cpu2_dead != 0U) ? FAULT_IPC : g_ipc_c2_c1.fault;
    o->conv_not_ready[0] = g_fsm1.not_ready;
    o->conv_not_ready[1] = g_ipc_c2_c1.not_ready;
    o->conv_mode[0]      = g_ctx1.cfg.ctrl_mode;
    o->conv_mode[1]      = g_cfg.conv[1].ctrl_mode;
    o->din               = g_din;
    o->cm_seq_seen       = s_cm_seq_seen;

    o->p[0] = g_ctx1.mon.p;           o->p[1] = g_ipc_c2_c1.mon.p;
    o->q[0] = g_ctx1.mon.q;           o->q[1] = g_ipc_c2_c1.mon.q;
    o->omega[0] = g_ctx1.mon.omega;   o->omega[1] = g_ipc_c2_c1.mon.omega;
    for (k = 0U; k < 3U; k++)
    {
        o->vrms[k]      = g_ctx1.mon.vrms[k];
        o->vrms[3U + k] = g_ipc_c2_c1.mon.vrms[k];
        o->irms[k]      = g_ctx1.mon.irms[k];
        o->irms[3U + k] = g_ipc_c2_c1.mon.irms[k];
    }
    o->vdc    = g_phys[g_conv_ch_map[0].vdc];
    o->vdc2   = g_phys[g_conv_ch_map[0].vdc2];
    o->idc[0] = g_phys[CH_IDC_1];
    o->idc[1] = g_phys[CH_IDC_2];
    o->idc[2] = g_phys[CH_IDC_3];
    o->sens[0] = g_phys[CH_SENS_1];
    o->sens[1] = g_phys[CH_SENS_2];
    o->sens[2] = g_phys[CH_SENS_3];
    o->heartbeat++;
}

/* LED_1 vida de CPU1, LED_2 vida de CPU2, LED_3 algún conv. en marcha, LED_4 fallo */
static void leds_update(void)
{
    const uint16_t st2 = g_ipc_c2_c1.state;
    board_set_led(0U, (uint16_t)((s_ms / 250UL) & 1UL));                    /* LED_1: vida CPU1 */
    board_set_led(1U, (uint16_t)((g_cpu2_dead == 0U) && (((s_ms / 250UL) & 1UL) != 0UL)));
    board_set_led(2U, (uint16_t)((g_fsm1.state == CS_RUN) || (st2 == CS_RUN)));
    board_set_led(3U, (uint16_t)((g_fsm1.state == CS_FAULT) || (st2 == CS_FAULT)));
}

/* Tarea de 1 ms, en el bucle de fondo: la interrumpe la ISR de control. Aquí caben
 * tareas lentas nuevas (lógica del armario, contactores, sensores).          */
void supervisor_step_1ms(void)
{
    const volatile ipc_cm_c1_t *src;
    uint32_t hb;

    s_ms++;
    adc_read_slow();

    /* Entradas */
    g_din        = board_read_din();
    g_drv_faults = board_read_driver_faults();
#if (DIN_EMERGENCY_STOP >= 0)
    g_estop = (uint16_t)((g_din & (1U << DIN_EMERGENCY_STOP)) != 0U);
#else
    g_estop = 0U;
#endif

    /* Órdenes: CM (CAN) o modo local */
    if (g_ipc_cm_c1.seq != s_cm_seq_seen)
    {
        s_cm_seq_seen   = g_ipc_cm_c1.seq;
        s_cm_last_rx_ms = s_ms;
    }
    if (g_local_enable != 0U)
    {
        src = &g_local;
        g_comm_timeout = 0U;
    }
    else
    {
        src = &g_ipc_cm_c1;
        g_comm_timeout = (uint16_t)((g_cfg.can_timeout_ms != 0UL) &&
                                    ((src->flags & CMF_START_FSM) != 0UL) &&
                                    ((s_ms - s_cm_last_rx_ms) > g_cfg.can_timeout_ms));
    }

    /* Vida de CPU2 */
    hb = g_ipc_c2_c1.heartbeat;
    if (hb != s_c2_hb_last)
    {
        s_c2_hb_last = hb;
        s_c2_hb_ms   = s_ms;
    }
    g_cpu2_dead = (uint16_t)((s_ms - s_c2_hb_ms) > CPU2_DEAD_MS);

    apply_mode_requests(src);
    build_orders(src);
    drivers_update();

    /* Configuración nueva -> conv.1 (en la ISR) y conv.2 (por MSGRAM) */
    if (g_cfg.seq != s_cfg_seq_seen)
    {
        s_cfg_seq_seen      = g_cfg.seq;
        g_ipc_c1_c2.cfg     = g_cfg.conv[1];
        g_ipc_c1_c2.cfg_seq = s_cfg_seq_seen;
        g_cfg1_pending      = 1U;
    }

    leds_update();
    board_kick_watchdog();
    publish_to_cm();
}
