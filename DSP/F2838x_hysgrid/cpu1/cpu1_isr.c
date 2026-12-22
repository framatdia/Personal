/*============================================================================
 *  cpu1_isr.c  -  ISR de control de 20 kHz (ADCA1), ISR de trip y tarea
 *                 lenta de 1 kHz (CPU-Timer0)
 *
 *  Secuencia de la ISR de control:
 *    1. Recoge las 21 medidas que el DMA ha dejado en RAM y las escala.
 *    2. Publica medidas, consignas y orden del conv.2 en MSGRAM y levanta
 *       IPC FLAG0: CPU2 calcula su convertidor en paralelo.
 *    3. Aplica configuración nueva del conv.1 si la hay.
 *    4. ctrl_step del conv.1 -> FSM del conv.1 -> CMPA de ePWM1..4 (DMA).
 *===========================================================================*/
#include "driverlib.h"
#include "device.h"
#include "cpu1.h"
#include "drv_pwm.h"

/*--- Memoria compartida ------------------------------------------------------*/
#pragma DATA_SECTION(g_ipc_c1_c2, "MSGRAM_APP_C1_C2")
volatile ipc_c1_c2_t g_ipc_c1_c2;
#pragma DATA_SECTION(g_ipc_c2_c1, "MSGRAM_APP_C2_C1")
volatile ipc_c2_c1_t g_ipc_c2_c1;
#pragma DATA_SECTION(g_ipc_c1_cm, "MSGRAM_APP_C1_CM")
volatile ipc_c1_cm_t g_ipc_c1_cm;
#pragma DATA_SECTION(g_ipc_cm_c1, "MSGRAM_APP_CM_C1")
volatile ipc_cm_c1_t g_ipc_cm_c1;

/*--- Estado del convertidor 1 -----------------------------------------------*/
conv_ctx_t g_ctx1;
conv_fsm_t g_fsm1;

volatile conv_order_t g_order[2];
volatile uint16_t     g_cfg1_pending;
volatile uint16_t     g_cfg1_refused;

volatile float    g_phys[CH_COUNT + 1];
volatile uint16_t g_raw[CH_COUNT + 1];
volatile uint32_t g_isr_count;
volatile uint32_t g_isr_cycles;

volatile uint32_t g_isr_cycles_max;
volatile uint32_t g_adc_ovf;        /* ISR perdidas (ADCINT1 con la anterior sin atender) */

/* Sincronismo ADC-PWM: cuentas de ePWM1 (10 ns) transcurridas desde el evento
 * que disparó el ADC hasta la entrada en la ISR. [0]: CTR = 0 (sube),
 * [1]: CTR = PRD (baja). Escribir min = 0xFFFF y max = 0 para reiniciar.      */
volatile uint16_t g_sync_min[2] = { 0xFFFFU, 0xFFFFU };
volatile uint16_t g_sync_max[2];
volatile uint32_t g_sync_n[2];

conv_meas_t g_meas1;
static conv_refs_t s_refs1;
conv_duty_t g_duty1;

void isr_init(void)
{
    ctrl_init(&g_ctx1, (const conv_cfg_t *)&g_cfg.conv[0], CTRL_TS);
    conv_fsm_init(&g_fsm1, 0U);

    Interrupt_register(INT_ADCA1, &isr_adca1_ctrl);
    Interrupt_register(INT_EPWM1_TZ, &isr_epwm1_tz);
    Interrupt_register(INT_TIMER0, &isr_timer0_slow);

    /* CPU-Timer0 a 1 kHz: dispara las SOC lentas y marca la tarea lenta */
    CPUTimer_setPeriod(CPUTIMER0_BASE, (uint32_t)(SYSCLK_HZ / SLOW_TASK_HZ) - 1UL);
    CPUTimer_setPreScaler(CPUTIMER0_BASE, 0U);
    CPUTimer_stopTimer(CPUTIMER0_BASE);
    CPUTimer_reloadTimerCounter(CPUTIMER0_BASE);
    CPUTimer_enableInterrupt(CPUTIMER0_BASE);

    /* Contador libre para medir la duración de la ISR */
    CPUTimer_setPeriod(CPUTIMER2_BASE, 0xFFFFFFFFUL);
    CPUTimer_setPreScaler(CPUTIMER2_BASE, 0U);
    CPUTimer_startTimer(CPUTIMER2_BASE);

    Interrupt_enable(INT_ADCA1);
    Interrupt_enable(INT_EPWM1_TZ);
    Interrupt_enable(INT_TIMER0);
    CPUTimer_startTimer(CPUTIMER0_BASE);
}

#pragma CODE_SECTION(isr_adca1_ctrl, ".TI.ramfunc")
__interrupt void isr_adca1_ctrl(void)
{
    const uint32_t t0 = CPUTimer_getTimerCount(CPUTIMER2_BASE);
    const uint16_t ctr = HWREGH(EPWM1_BASE + EPWM_O_TBCTR);
    const uint16_t dn  = (uint16_t)((HWREGH(EPWM1_BASE + EPWM_O_TBSTS) & EPWM_TBSTS_CTRDIR) == 0U);
    const uint16_t lag = (dn != 0U) ? (uint16_t)(EPWM_TBPRD - ctr) : ctr;
    uint16_t fault, run;

    g_sync_n[dn]++;
    if (lag < g_sync_min[dn]) { g_sync_min[dn] = lag; }
    if (lag > g_sync_max[dn]) { g_sync_max[dn] = lag; }

    /* 1. Medidas */
    adc_read_fast();

    /* 2. Convertidor 2 -> CPU2 (si sigue ocupado con el ciclo anterior, CPU2
     *    lo detecta por el número de secuencia)                              */
    adc_fill_meas(1U, (conv_meas_t *)&g_ipc_c1_c2.meas);
    g_ipc_c1_c2.refs      = g_order[1].refs;
    g_ipc_c1_c2.cmd       = g_order[1].cmd;
    g_ipc_c1_c2.ext_fault = g_order[1].ext_fault;
    g_ipc_c1_c2.seq++;
    IPC_setFlagLtoR(IPC_CPU1_L_CPU2_R, IPC_FLAG_MEAS);

    /* 3. Configuración nueva del conv.1 (se aplica aquí para no cambiarla a
     *    mitad de un paso de control)                                        */
    if (g_cfg1_pending != 0U)
    {
        /* Si el cambio de modo se rechaza (en marcha), se reintenta en cada
         * ciclo y se aplica en cuanto el convertidor pare.                  */
        g_cfg1_refused = ctrl_set_cfg(&g_ctx1, (const conv_cfg_t *)&g_cfg.conv[0],
                                      (uint16_t)(g_fsm1.state == CS_RUN));
        g_cfg1_pending = g_cfg1_refused;
    }

    /* 4. Convertidor 1 */
    adc_fill_meas(0U, &g_meas1);
    s_refs1     = g_order[0].refs;
    s_refs1.run = (uint16_t)(g_fsm1.state == CS_RUN);

    fault = ctrl_step(&g_ctx1, &g_meas1, &s_refs1, &g_duty1);
    run   = conv_fsm_step(&g_fsm1, g_order[0].cmd, fault, g_order[0].ext_fault,
                          g_ctx1.cfg.fsm_bypass, g_ctx1.cfg.wires);
    (void)run;
    /* También en parado (la PWM está disparada, a 0): así al dar marcha el
     * primer ciclo ya sale con el índice calculado y no con el último usado */
    pwm_conv_set_duty(0U, &g_duty1);

    dbg_log_step();

    g_isr_count++;
    g_isr_cycles = t0 - CPUTimer_getTimerCount(CPUTIMER2_BASE);  /* cuenta hacia abajo */
    if (g_isr_cycles > g_isr_cycles_max)
    {
        g_isr_cycles_max = g_isr_cycles;
    }

    if (ADC_getInterruptOverflowStatus(ADCA_BASE, ADC_INT_NUMBER1))
    {
        ADC_clearInterruptOverflowStatus(ADCA_BASE, ADC_INT_NUMBER1);
        g_adc_ovf++;
    }
    ADC_clearInterruptStatus(ADCA_BASE, ADC_INT_NUMBER1);
    Interrupt_clearACKGroup(INTERRUPT_ACK_GROUP1);
}

/* Trip del conv.1 (CMPSS, PPB, fault de driver o forzado por software).
 * La PWM ya está a 0 por hardware; aquí sólo se registra. La FSM lo verá
 * en el siguiente ciclo de control.                                         */
volatile uint32_t g_trip_status;
volatile uint16_t g_trip_drv_faults;
volatile uint32_t g_tz1_count;

__interrupt void isr_epwm1_tz(void)
{
    if (pwm_conv_hw_trip(0U) != 0U)
    {
        g_trip_status     = protect_status();
        g_trip_drv_faults = board_read_driver_faults();
    }
    g_tz1_count++;
    pwm_conv_tz_ack(0U);
    Interrupt_clearACKGroup(INTERRUPT_ACK_GROUP2);
}

/* 1 kHz: sólo levanta la marca; el trabajo se hace en el bucle de fondo */
volatile uint16_t g_tick_1ms;

__interrupt void isr_timer0_slow(void)
{
    g_tick_1ms++;
    Interrupt_clearACKGroup(INTERRUPT_ACK_GROUP1);
}
