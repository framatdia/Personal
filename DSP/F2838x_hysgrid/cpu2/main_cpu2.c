/*============================================================================
 *  main_cpu2.c  -  CPU2: control del convertidor 2 (ePWM5..8)
 *
 *  CPU2 no toca pines, ADC ni X-BAR: recibe del CPU1, por MSGRAM, las
 *  medidas ya escaladas, las consignas, la orden y la configuración del
 *  conv.2. La ISR la dispara el IPC FLAG0 que CPU1 levanta en cada ciclo de
 *  20 kHz, justo después de leer el ADC.
 *===========================================================================*/
#include <string.h>
#include "driverlib.h"
#include "device.h"
#include "ipc_shared.h"
#include "ctrl.h"
#include "conv_fsm.h"
#include "drv_pwm.h"

#define CPU1_LOST_MS    2U      /* sin ciclos de control en marcha -> disparo */

#pragma DATA_SECTION(g_ipc_c1_c2, "MSGRAM_APP_C1_C2")
volatile ipc_c1_c2_t g_ipc_c1_c2;
#pragma DATA_SECTION(g_ipc_c2_c1, "MSGRAM_APP_C2_C1")
volatile ipc_c2_c1_t g_ipc_c2_c1;

conv_ctx_t g_ctx2;
conv_fsm_t g_fsm2;

volatile uint32_t g_isr2_count;
volatile uint32_t g_isr2_overrun;   /* CPU1 publicó dos ciclos sin que CPU2 acabara */
volatile uint32_t g_tz2_count;

static conv_cfg_t  s_cfg;
static conv_meas_t s_meas;
static conv_refs_t s_refs;
static conv_duty_t s_duty;
volatile uint32_t  g_isr2_cycles_max;
static uint32_t    s_cfg_seq_applied;
static uint32_t    s_last_seq;

__interrupt void isr_ipc_ctrl(void);
__interrupt void isr_epwm5_tz(void);

#pragma CODE_SECTION(isr_ipc_ctrl, ".TI.ramfunc")
__interrupt void isr_ipc_ctrl(void)
{
    const uint32_t t0 = CPUTimer_getTimerCount(CPUTIMER2_BASE);
    uint16_t cmd, ext, fault, run;
    uint32_t seq;

    seq    = g_ipc_c1_c2.seq;
    s_meas = *(const conv_meas_t *)&g_ipc_c1_c2.meas;
    s_refs = *(const conv_refs_t *)&g_ipc_c1_c2.refs;
    cmd    = g_ipc_c1_c2.cmd;
    ext    = g_ipc_c1_c2.ext_fault;

    if ((seq - s_last_seq) > 1UL)
    {
        g_isr2_overrun++;
    }
    s_last_seq = seq;

    /* Configuración nueva: se reintenta mientras el cambio de modo se
     * rechace por estar en marcha.                                          */
    if (g_ipc_c1_c2.cfg_seq != s_cfg_seq_applied)
    {
        s_cfg = *(const conv_cfg_t *)&g_ipc_c1_c2.cfg;
        g_ipc_c2_c1.cfg_refused = ctrl_set_cfg(&g_ctx2, &s_cfg,
                                               (uint16_t)(g_fsm2.state == CS_RUN));
        if (g_ipc_c2_c1.cfg_refused == 0U)
        {
            s_cfg_seq_applied = g_ipc_c1_c2.cfg_seq;
            g_ipc_c2_c1.cfg_seq_applied = s_cfg_seq_applied;
        }
    }

    s_refs.run = (uint16_t)(g_fsm2.state == CS_RUN);
    fault = ctrl_step(&g_ctx2, &s_meas, &s_refs, &s_duty);
    run   = conv_fsm_step(&g_fsm2, cmd, fault, ext, g_ctx2.cfg.fsm_bypass, g_ctx2.cfg.wires);
    (void)run;
    /* También en parado (la PWM está disparada, a 0): así al dar marcha el
     * primer ciclo ya sale con el índice calculado y no con el último usado */
    pwm_conv_set_duty(1U, &s_duty);

    /* Estado para CPU1 */
    g_ipc_c2_c1.state     = g_fsm2.state;
    g_ipc_c2_c1.fault     = g_fsm2.fault;
    g_ipc_c2_c1.not_ready = g_fsm2.not_ready;
    g_ipc_c2_c1.n_trips   = g_fsm2.n_trips;
    g_ipc_c2_c1.tripped   = pwm_conv_tripped(1U);
    g_ipc_c2_c1.mon       = g_ctx2.mon;
    g_ipc_c2_c1.seq_done  = seq;

    g_isr2_count++;
    g_ipc_c2_c1.isr_cycles = t0 - CPUTimer_getTimerCount(CPUTIMER2_BASE);

    if (g_ipc_c2_c1.isr_cycles > g_isr2_cycles_max)
    {
        g_isr2_cycles_max = g_ipc_c2_c1.isr_cycles;
    }

    IPC_ackFlagRtoL(IPC_CPU2_L_CPU1_R, IPC_FLAG_MEAS);
    Interrupt_clearACKGroup(INTERRUPT_ACK_GROUP1);
}

__interrupt void isr_epwm5_tz(void)
{
    g_tz2_count++;
    pwm_conv_tz_ack(1U);
    Interrupt_clearACKGroup(INTERRUPT_ACK_GROUP2);
}

void main(void)
{
    uint32_t last_count = 0UL;
    uint16_t lost_ms = 0U;

    Device_init();
    Interrupt_initModule();
    Interrupt_initVectorTable();
    IPC_clearFlagLtoR(IPC_CPU2_L_CPU1_R, IPC_FLAG_ALL);
    memset((void *)&g_ipc_c2_c1, 0, sizeof(g_ipc_c2_c1));

    /* Espera a CPU1 (ya ha dejado la configuración del conv.2 en MSGRAM) */
    while (!IPC_isFlagBusyRtoL(IPC_CPU2_L_CPU1_R, IPC_FLAG_BOOT))
    {
    }
    IPC_ackFlagRtoL(IPC_CPU2_L_CPU1_R, IPC_FLAG_BOOT);
    IPC_setFlagLtoR(IPC_CPU2_L_CPU1_R, IPC_FLAG_BOOT);

    s_cfg = *(const conv_cfg_t *)&g_ipc_c1_c2.cfg;
    s_cfg_seq_applied = g_ipc_c1_c2.cfg_seq;
    g_ipc_c2_c1.cfg_seq_applied = s_cfg_seq_applied;
    ctrl_init(&g_ctx2, &s_cfg, CTRL_TS);
    conv_fsm_init(&g_fsm2, 1U);

    /* ePWM5..8: las bases de tiempos arrancan cuando CPU1 pone GTBCLKSYNC */
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_TBCLKSYNC);
    DMA_initController();       /* DMA de CPU2: CH5 lleva los CMPA */
    DMA_setEmulationMode(DMA_EMULATION_FREE_RUN);
    pwm_conv_init(1U);

    CPUTimer_setPeriod(CPUTIMER2_BASE, 0xFFFFFFFFUL);
    CPUTimer_setPreScaler(CPUTIMER2_BASE, 0U);
    CPUTimer_startTimer(CPUTIMER2_BASE);

    IPC_registerInterrupt(IPC_CPU2_L_CPU1_R, IPC_INT0, isr_ipc_ctrl);
    Interrupt_register(INT_EPWM5_TZ, &isr_epwm5_tz);
    Interrupt_enable(INT_EPWM5_TZ);

    IPC_setFlagLtoR(IPC_CPU2_L_CPU1_R, IPC_FLAG_PWM_READY);

    EINT;
    ERTM;

    /* Bucle de fondo: latido y vigilancia de CPU1 */
    for (;;)
    {
        DEVICE_DELAY_US(1000U);
        g_ipc_c2_c1.heartbeat++;

        if (g_isr2_count != last_count)
        {
            last_count = g_isr2_count;
            lost_ms = 0U;
        }
        else if (lost_ms < 0xFFFFU)
        {
            lost_ms++;
        }

        /* Si CPU1 deja de mandar ciclos con el conv.2 en marcha, la PWM se
         * quedaría con el último ciclo de trabajo: se dispara.              */
        if ((lost_ms >= CPU1_LOST_MS) && (g_fsm2.state == CS_RUN))
        {
            DINT;
            pwm_conv_trip(1U);
            g_fsm2.state = CS_FAULT;
            g_fsm2.fault = FAULT_IPC;
            g_ipc_c2_c1.state = CS_FAULT;
            g_ipc_c2_c1.fault = FAULT_IPC;
            EINT;
        }
    }
}
