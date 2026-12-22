/*============================================================================
 *  drv_pwm.c  -  ePWM de un convertidor
 *===========================================================================*/
#include "driverlib.h"
#include "drv_pwm.h"
#include "app_config.h"

static const uint32_t s_base[2][4] =
{
    { EPWM1_BASE, EPWM2_BASE, EPWM3_BASE, EPWM4_BASE },
    { EPWM5_BASE, EPWM6_BASE, EPWM7_BASE, EPWM8_BASE },
};

/*--- DMA: ciclos de trabajo -> CMPA de las 4 ramas ---------------------------
 * Como el DMACH2 del código antiguo: la ISR deja los 4 valores en RAM y el
 * DMA los lleva a los CMPA en una sola ráfaga (los ePWM están separados 0x100
 * palabras). Cada CPU usa su propio DMA, canal 5, disparado por software.   */
#define PWM_DMA_BASE        DMA_CH5_BASE
#define EPWM_STRIDE         ((int16_t)(EPWM2_BASE - EPWM1_BASE))
#define EPWM_CMPA_ADDR(b)   ((b) + EPWM_O_CMPA + 1U)    /* parte alta: CMPA   */

#pragma DATA_SECTION(g_duty_dma, "DMA_DUTY")
volatile uint16_t g_duty_dma[4];

static void duty_dma_init(uint16_t conv)
{
    DMA_configAddresses(PWM_DMA_BASE, (const void *)EPWM_CMPA_ADDR(s_base[conv][0]),
                        (const void *)&g_duty_dma[0]);
    DMA_configBurst(PWM_DMA_BASE, 4U, 1, EPWM_STRIDE);
    DMA_configTransfer(PWM_DMA_BASE, 1UL, 0, 0);
    DMA_configMode(PWM_DMA_BASE, DMA_TRIGGER_SOFTWARE,
                   DMA_CFG_ONESHOT_DISABLE | DMA_CFG_CONTINUOUS_ENABLE | DMA_CFG_SIZE_16BIT);
    DMA_disableInterrupt(PWM_DMA_BASE);
    DMA_enableTrigger(PWM_DMA_BASE);        /* habilita también DMA_forceTrigger */
    DMA_startChannel(PWM_DMA_BASE);
}

/* TRIP de cada convertidor + TRIP7 común */
static const uint16_t s_trip_mask[2] =
{
    EPWM_DC_COMBINATIONAL_TRIPIN4 | EPWM_DC_COMBINATIONAL_TRIPIN7,
    EPWM_DC_COMBINATIONAL_TRIPIN5 | EPWM_DC_COMBINATIONAL_TRIPIN7,
};

static void leg_init(uint32_t base, uint16_t is_master, uint16_t trip_mask)
{
    /* Base de tiempos: up-down, TBCLK = EPWMCLK */
    EPWM_setEmulationMode(base, EPWM_EMULATION_FREE_RUN);
    EPWM_setClockPrescaler(base, EPWM_CLOCK_DIVIDER_1, EPWM_HSCLOCK_DIVIDER_1);
    EPWM_setPeriodLoadMode(base, EPWM_PERIOD_SHADOW_LOAD);
    EPWM_setTimeBasePeriod(base, EPWM_TBPRD);
    EPWM_setTimeBaseCounter(base, 0U);
    EPWM_setTimeBaseCounterMode(base, EPWM_COUNTER_MODE_UP_DOWN);
    EPWM_setPhaseShift(base, 0U);

    /* Sincronismo: ePWM1 es la referencia de las 8 ramas */
    if (is_master != 0U)
    {
#if (EXT_SYNC_IN == 1)
        EPWM_setSyncInPulseSource(base, EPWM_SYNC_IN_PULSE_SRC_INPUTXBAR_OUT5);
        EPWM_enablePhaseShiftLoad(base);
#else
        EPWM_setSyncInPulseSource(base, EPWM_SYNC_IN_PULSE_SRC_DISABLE);
        EPWM_disablePhaseShiftLoad(base);
#endif
        EPWM_enableSyncOutPulseSource(base, EPWM_SYNC_OUT_PULSE_ON_CNTR_ZERO);
    }
    else
    {
        EPWM_setSyncInPulseSource(base, EPWM_SYNC_IN_PULSE_SRC_SYNCOUT_EPWM1);
        EPWM_setCountModeAfterSync(base, EPWM_COUNT_MODE_UP_AFTER_SYNC);
        EPWM_enablePhaseShiftLoad(base);
    }

    /* Comparador A con sombra en CTR = 0 y CTR = PRD */
    EPWM_setCounterCompareShadowLoadMode(base, EPWM_COUNTER_COMPARE_A,
                                         EPWM_COMP_LOAD_ON_CNTR_ZERO_PERIOD);
    EPWM_setCounterCompareValue(base, EPWM_COUNTER_COMPARE_A, EPWM_TBPRD / 2U);

    /* A en alto mientras TBCTR < CMPA: duty = CMPA / TBPRD */
    EPWM_setActionQualifierAction(base, EPWM_AQ_OUTPUT_A, EPWM_AQ_OUTPUT_LOW,
                                  EPWM_AQ_OUTPUT_ON_TIMEBASE_UP_CMPA);
    EPWM_setActionQualifierAction(base, EPWM_AQ_OUTPUT_A, EPWM_AQ_OUTPUT_HIGH,
                                  EPWM_AQ_OUTPUT_ON_TIMEBASE_DOWN_CMPA);

    /* Banda muerta: complementaria activa en alto (B = not A con retardos) */
    EPWM_setRisingEdgeDeadBandDelayInput(base, EPWM_DB_INPUT_EPWMA);
    EPWM_setFallingEdgeDeadBandDelayInput(base, EPWM_DB_INPUT_EPWMA);
    EPWM_setDeadBandDelayPolarity(base, EPWM_DB_RED, EPWM_DB_POLARITY_ACTIVE_HIGH);
    EPWM_setDeadBandDelayPolarity(base, EPWM_DB_FED, EPWM_DB_POLARITY_ACTIVE_LOW);
    EPWM_setDeadBandDelayMode(base, EPWM_DB_RED, true);
    EPWM_setDeadBandDelayMode(base, EPWM_DB_FED, true);
    EPWM_setRisingEdgeDelayCount(base, EPWM_DB_COUNTS);
    EPWM_setFallingEdgeDelayCount(base, EPWM_DB_COUNTS);

    /* Disparo: (TRIP del conv. OR TRIP7) -> DCAH -> DCAEVT1 -> one-shot */
    EPWM_selectDigitalCompareTripInput(base, EPWM_DC_TRIP_COMBINATION, EPWM_DC_TYPE_DCAH);
    EPWM_enableDigitalCompareTripCombinationInput(base, trip_mask, EPWM_DC_TYPE_DCAH);
    EPWM_setTripZoneDigitalCompareEventCondition(base, EPWM_TZ_DC_OUTPUT_A1,
                                                 EPWM_TZ_EVENT_DCXH_HIGH);
    EPWM_setDigitalCompareEventSource(base, EPWM_DC_MODULE_A, EPWM_DC_EVENT_1,
                                      EPWM_DC_EVENT_SOURCE_ORIG_SIGNAL);
    EPWM_setDigitalCompareEventSyncMode(base, EPWM_DC_MODULE_A, EPWM_DC_EVENT_1,
                                        EPWM_DC_EVENT_INPUT_NOT_SYNCED);
    EPWM_enableTripZoneSignals(base, EPWM_TZ_SIGNAL_DCAEVT1);
    EPWM_setTripZoneAction(base, EPWM_TZ_ACTION_EVENT_TZA, EPWM_TZ_ACTION_LOW);
    EPWM_setTripZoneAction(base, EPWM_TZ_ACTION_EVENT_TZB, EPWM_TZ_ACTION_LOW);
    EPWM_setTripZoneAction(base, EPWM_TZ_ACTION_EVENT_DCAEVT1, EPWM_TZ_ACTION_LOW);

    /* Arranca disparada */
    EPWM_forceTripZoneEvent(base, EPWM_TZ_FORCE_EVENT_OST);
}

void pwm_conv_init(uint16_t conv)
{
    uint16_t k;
    for (k = 0U; k < 4U; k++)
    {
        leg_init(s_base[conv][k], (uint16_t)((conv == 0U) && (k == 0U)), s_trip_mask[conv]);
    }
    for (k = 0U; k < 4U; k++)
    {
        g_duty_dma[k] = EPWM_TBPRD / 2U;
    }
    duty_dma_init(conv);

    /* La interrupción de trip (primera rama del convertidor) se habilita al
     * liberar la PWM. Con OST activo, borrar el flag de interrupción genera
     * otra al instante: si quedara habilitada, la CPU no saldría de la ISR.  */
}

/* Desde la ISR de trip: la interrupción no vuelve hasta el próximo rearme */
void pwm_conv_tz_ack(uint16_t conv)
{
    EPWM_disableTripZoneInterrupt(s_base[conv][0], EPWM_TZ_INTERRUPT_OST);
    EPWM_clearTripZoneFlag(s_base[conv][0], EPWM_TZ_INTERRUPT);
}

#ifdef __TMS320C28XX__
__attribute__((ramfunc))
#endif
void pwm_conv_set_duty(uint16_t conv, const conv_duty_t *d)
{
    (void)conv;             /* el destino lo fijó duty_dma_init */
    const float half = 0.5f * (float)EPWM_TBPRD;
    const float eta[4] = { d->a, d->b, d->c, d->n };
    uint16_t k;
    float c;

    for (k = 0U; k < 4U; k++)
    {
        c = half * (eta[k] + 1.0f);
        if (c < 0.0f)               { c = 0.0f; }
        if (c > (float)EPWM_TBPRD)  { c = (float)EPWM_TBPRD; }
        g_duty_dma[k] = (uint16_t)c;
    }
    DMA_forceTrigger(PWM_DMA_BASE);
}

void pwm_conv_trip(uint16_t conv)
{
    uint16_t k;
    for (k = 0U; k < 4U; k++)
    {
        EPWM_forceTripZoneEvent(s_base[conv][k], EPWM_TZ_FORCE_EVENT_OST);
    }
}

void pwm_conv_release(uint16_t conv, uint32_t wires)
{
    const uint16_t n_legs = (wires == 4U) ? 4U : 3U;
    uint16_t k;
    for (k = 0U; k < n_legs; k++)
    {
        EPWM_clearTripZoneFlag(s_base[conv][k], EPWM_TZ_INTERRUPT | EPWM_TZ_FLAG_OST |
                                                EPWM_TZ_FLAG_DCAEVT1);
        EPWM_clearOneShotTripZoneFlag(s_base[conv][k], EPWM_TZ_OST_FLAG_DCAEVT1);
    }
    /* Con 3 hilos la rama de neutro sigue disparada (OST), pero hay que borrar
     * su DCAEVT1: pwm_conv_hw_trip() mira las cuatro ramas y, si quedara de un
     * disparo anterior, el convertidor volvería a FAULT en cada arranque.    */
    for (; k < 4U; k++)
    {
        EPWM_forceTripZoneEvent(s_base[conv][k], EPWM_TZ_FORCE_EVENT_OST);
        EPWM_clearTripZoneFlag(s_base[conv][k], EPWM_TZ_FLAG_DCAEVT1);
    }
    EPWM_enableTripZoneInterrupt(s_base[conv][0], EPWM_TZ_INTERRUPT_OST);
}

uint16_t pwm_conv_tripped(uint16_t conv)
{
    uint16_t k, m = 0U;
    for (k = 0U; k < 4U; k++)
    {
        if ((EPWM_getTripZoneFlagStatus(s_base[conv][k]) & EPWM_TZ_FLAG_OST) != 0U)
        {
            m |= (uint16_t)(1U << k);
        }
    }
    return m;
}

uint16_t pwm_conv_hw_trip(uint16_t conv)
{
    uint16_t k;
    for (k = 0U; k < 4U; k++)
    {
        if ((EPWM_getTripZoneFlagStatus(s_base[conv][k]) & EPWM_TZ_FLAG_DCAEVT1) != 0U)
        {
            return 1U;
        }
    }
    return 0U;
}
