/*============================================================================
 *  main_cpu1.c  -  CPU1: maestro del sistema y control del convertidor 1
 *
 *  Arranque:
 *    1. Configuración por defecto (app_config.c) -> g_cfg.
 *    2. Relojes, reparto de periféricos, pines; arranque de CPU2 y CM.
 *    3. ADC, protecciones HW (CMPSS, PPB, X-BAR), ePWM1..4.
 *    4. Espera a que CPU2 tenga ePWM5..8 listas y arranca todas las bases
 *       de tiempos a la vez (GTBCLKSYNC).
 *    5. Bucle de fondo: tarea de 1 kHz (supervisor).
 *===========================================================================*/
#include <string.h>
#include "driverlib.h"
#include "device.h"
#include "cpu1.h"
#include "drv_pwm.h"

#define CPU2_BOOT_TIMEOUT_US    2000000UL

extern volatile uint16_t g_tick_1ms;
volatile uint16_t g_cpu2_boot_ok;

/* Espera un flag de CPU2 con timeout (para poder depurar CPU1 solo) */
static uint16_t wait_cpu2_flag(uint32_t flag, uint32_t timeout_us)
{
    uint32_t t = 0UL;
    while (!IPC_isFlagBusyRtoL(IPC_CPU1_L_CPU2_R, flag))
    {
        DEVICE_DELAY_US(10U);
        t += 10UL;
        if (t >= timeout_us)
        {
            return 0U;
        }
    }
    IPC_ackFlagRtoL(IPC_CPU1_L_CPU2_R, flag);
    return 1U;
}

void main(void)
{
    uint16_t last_tick = 0U;

    cfg_load_defaults();
    board_init_system();

    Interrupt_initModule();
    Interrupt_initVectorTable();
    IPC_clearFlagLtoR(IPC_CPU1_L_CPU2_R, IPC_FLAG_ALL);

    /* MSGRAM propias a cero (no se inicializan con .cinit: NOINIT) */
    memset((void *)&g_ipc_c1_c2, 0, sizeof(g_ipc_c1_c2));
    memset((void *)&g_ipc_c1_cm, 0, sizeof(g_ipc_c1_cm));
    memset((void *)&g_local,     0, sizeof(g_local));

    adc_init();
    protect_init();

    /* ePWM1..4 (conv.1). ePWM1 dispara el ADC en CTR = 0 y CTR = PRD. */
    pwm_conv_init(0U);
    EPWM_setADCTriggerSource(EPWM1_BASE, EPWM_SOC_A, EPWM_SOC_TBCTR_ZERO_OR_PERIOD);
    EPWM_setADCTriggerEventPrescale(EPWM1_BASE, EPWM_SOC_A, 1U);
    EPWM_enableADCTrigger(EPWM1_BASE, EPWM_SOC_A);

    supervisor_init();
    dbg_log_init();
    isr_init();

    /* CPU2: arranque y ePWM5..8 configuradas */
    IPC_setFlagLtoR(IPC_CPU1_L_CPU2_R, IPC_FLAG_BOOT);
    g_cpu2_boot_ok = wait_cpu2_flag(IPC_FLAG_BOOT, CPU2_BOOT_TIMEOUT_US);
    if (g_cpu2_boot_ok != 0U)
    {
        g_cpu2_boot_ok = wait_cpu2_flag(IPC_FLAG_PWM_READY, CPU2_BOOT_TIMEOUT_US);
    }

    /* Todas las bases de tiempos arrancan a la vez (las de CPU1 y CPU2) */
    SysCtl_enablePeripheral(SYSCTL_PERIPH_CLK_GTBCLKSYNC);

    EINT;
    ERTM;

    for (;;)
    {
        if (g_tick_1ms != last_tick)
        {
            last_tick = g_tick_1ms;
            supervisor_step_1ms();
        }
    }
}
