/*============================================================================
 *  cpu1_protect.c  -  Protecciones por hardware y encaminamiento X-BAR
 *
 *  Comparadores analógicos (sólo las señales que caen en un pin CMPINxP):
 *     IM_1 -> CMPSS4   IM_5 -> CMPSS1   IM_7 -> CMPSS2
 *     VM_DC_1 -> CMPSS5 (sólo alta)     IM_DC_1 -> CMPSS7   IM_DC_3 -> CMPSS8
 *  Límites digitales del ADC (PPB) para el resto:
 *     IM_2 ADC-D PPB1   IM_3 ADC-A PPB1   IM_4 ADC-A PPB2
 *     IM_6 ADC-A PPB3   IM_8 ADC-A PPB4   VM_DC_2 ADC-C PPB1   IM_DC_2 ADC-D PPB2
 *  Faults de driver (activos a nivel bajo, invertidos en el pad):
 *     ramas 1..4 -> INPUTXBAR1..4      ramas 5..8 -> INPUTXBAR6..9
 *
 *  ePWM X-BAR (cada TRIP es la OR de sus mux habilitados):
 *     TRIP4 (conv.1, ePWM1..4): faults 1..4, CMPSS4, PPB IM_2/IM_3/IM_4
 *     TRIP5 (conv.2, ePWM5..8): faults 5..8, CMPSS1/2, PPB IM_6/IM_8
 *     TRIP7 (las 8 ePWM):       CMPSS5/7/8, PPB VM_DC_2/IM_DC_2, seta
 *
 *  Con BOARD_TYPHOON (HIL101) cambia el lado de continua: sólo CMPSS7 (Vdc,
 *  que entra por el pin de IM_DC_1) y PPB IM_DC_2.
 *
 *  Los umbrales salen de app_config.h (HW_TRIP_xxx) pasados a cuentas con
 *  la calibración del equipo. El DAC de los CMPSS usa VDDA (3.3 V) como
 *  referencia: VDAC está en ADCINB0, que en la placa es MV_1.
 *===========================================================================*/
#include "driverlib.h"
#include "board_pins.h"
#include "cpu1.h"

#define CMPSS_FILT_PRESCALE   9U    /* muestra cada 10 SYSCLK = 50 ns        */

typedef struct
{
    uint32_t base;
    uint16_t ch;
    uint16_t bipolar;
    float    limit;
} cmp_def_t;

static const cmp_def_t s_cmp[] =
{
    { CMPSS4_BASE, CH_IM_1,  1U, HW_TRIP_I_PHASE_A },
    { CMPSS1_BASE, CH_IM_5,  1U, HW_TRIP_I_PHASE_A },
    { CMPSS2_BASE, CH_IM_7,  1U, HW_TRIP_I_PHASE_A },
#if (BOARD == BOARD_TYPHOON)
    /* El HIL101 no excita VM_DC_1/2 ni IM_DC_3; la tensión de bus entra por el
     * pin de IM_DC_1 (CMPSS7), así que ese comparador vigila la sobretensión */
    { CMPSS7_BASE, CH_IDC_1, 0U, HW_TRIP_VDC_V     },
#else
    { CMPSS5_BASE, CH_VDC_1, 0U, HW_TRIP_VDC_V     },
    { CMPSS7_BASE, CH_IDC_1, 1U, HW_TRIP_I_DC_A    },
    { CMPSS8_BASE, CH_IDC_3, 1U, HW_TRIP_I_DC_A    },
#endif
};
#define N_CMP   (sizeof(s_cmp) / sizeof(s_cmp[0]))

typedef struct
{
    uint32_t base;
    uint16_t ppb;       /* ADC_PPBNumber */
    uint16_t soc;
    uint16_t ch;
    uint16_t bipolar;
    float    limit;
} ppb_def_t;

static const ppb_def_t s_ppb[] =
{
    { ADCD_BASE, ADC_PPB_NUMBER1, 0U, CH_IM_2,  1U, HW_TRIP_I_PHASE_A },
    { ADCA_BASE, ADC_PPB_NUMBER1, 0U, CH_IM_3,  1U, HW_TRIP_I_PHASE_A },
    { ADCA_BASE, ADC_PPB_NUMBER3, 3U, CH_IM_6,  1U, HW_TRIP_I_PHASE_A },
    { ADCA_BASE, ADC_PPB_NUMBER4, 5U, CH_IM_8,  1U, HW_TRIP_I_PHASE_A },
#if (BOARD == BOARD_TYPHOON)
    /* neutro del conv.1 por el pin de IM_DC_2 (ver g_conv_ch_map en calib.c) */
    { ADCD_BASE, ADC_PPB_NUMBER2, 2U, CH_IDC_2, 1U, HW_TRIP_I_PHASE_A },
#else
    { ADCA_BASE, ADC_PPB_NUMBER2, 1U, CH_IM_4,  1U, HW_TRIP_I_PHASE_A },
    { ADCD_BASE, ADC_PPB_NUMBER2, 2U, CH_IDC_2, 1U, HW_TRIP_I_DC_A    },
    { ADCC_BASE, ADC_PPB_NUMBER1, 2U, CH_VDC_2, 0U, HW_TRIP_VDC_V     },
#endif
};
#define N_PPB   (sizeof(s_ppb) / sizeof(s_ppb[0]))

static const uint16_t s_fault_pin[LEG_COUNT] = PINS_LEG_FAULT;
static const XBAR_InputNum s_fault_in[LEG_COUNT] =
{
    XBAR_INPUT1, XBAR_INPUT2, XBAR_INPUT3, XBAR_INPUT4,
    XBAR_INPUT6, XBAR_INPUT7, XBAR_INPUT8, XBAR_INPUT9,
};
/* mux de la ePWM X-BAR de cada INPUTXBARn usado para faults */
static const XBAR_EPWMMuxConfig s_fault_mux_cfg[LEG_COUNT] =
{
    XBAR_EPWM_MUX01_INPUTXBAR1, XBAR_EPWM_MUX03_INPUTXBAR2,
    XBAR_EPWM_MUX05_INPUTXBAR3, XBAR_EPWM_MUX07_INPUTXBAR4,
    XBAR_EPWM_MUX11_INPUTXBAR6, XBAR_EPWM_MUX17_INPUTXBAR7,
    XBAR_EPWM_MUX19_INPUTXBAR8, XBAR_EPWM_MUX21_INPUTXBAR9,
};
static const uint32_t s_fault_mux_bit[LEG_COUNT] =
{
    XBAR_MUX01, XBAR_MUX03, XBAR_MUX05, XBAR_MUX07,
    XBAR_MUX11, XBAR_MUX17, XBAR_MUX19, XBAR_MUX21,
};

/* Cuentas del ADC (ref. 3.0 V) -> cuentas del DAC del CMPSS (ref. VDDA 3.3 V) */
static uint16_t adc_to_dac(uint16_t adc_counts)
{
    uint32_t v = ((uint32_t)adc_counts * 30UL) / 33UL;
    return (uint16_t)((v > 4095UL) ? 4095UL : v);
}

static void limits_counts(uint16_t ch, float limit, uint16_t *hi, uint16_t *lo)
{
    uint16_t a = calib_to_counts(&g_calib[ch],  limit);
    uint16_t b = calib_to_counts(&g_calib[ch], -limit);
    *hi = (a > b) ? a : b;
    *lo = (a > b) ? b : a;
    /* Un umbral fuera del rango del ADC no dispararía nunca (ver app_config.h) */
    if (*hi > (4095U - HW_TRIP_MARGIN_CNT)) { *hi = 4095U - HW_TRIP_MARGIN_CNT; }
    if (*lo < HW_TRIP_MARGIN_CNT)           { *lo = HW_TRIP_MARGIN_CNT; }
}

static void cmpss_setup(const cmp_def_t *d)
{
    uint16_t hi, lo;
    limits_counts(d->ch, d->limit, &hi, &lo);

    CMPSS_enableModule(d->base);
    CMPSS_configHighComparator(d->base, CMPSS_INSRC_DAC);
    CMPSS_configLowComparator(d->base, CMPSS_INSRC_DAC | CMPSS_INV_INVERTED);
    CMPSS_configDAC(d->base, CMPSS_DACREF_VDDA | CMPSS_DACVAL_SYSCLK | CMPSS_DACSRC_SHDW);
    CMPSS_setDACValueHigh(d->base, adc_to_dac(hi));
    CMPSS_setDACValueLow(d->base, (d->bipolar != 0U) ? adc_to_dac(lo) : 0U);

    CMPSS_configFilterHigh(d->base, CMPSS_FILT_PRESCALE, HW_TRIP_FILTER_SAMP, HW_TRIP_FILTER_SAMP);
    CMPSS_configFilterLow(d->base, CMPSS_FILT_PRESCALE, HW_TRIP_FILTER_SAMP, HW_TRIP_FILTER_SAMP);
    CMPSS_initFilterHigh(d->base);
    CMPSS_initFilterLow(d->base);
    CMPSS_configOutputsHigh(d->base, CMPSS_TRIP_FILTER | CMPSS_TRIPOUT_FILTER);
    CMPSS_configOutputsLow(d->base, CMPSS_TRIP_FILTER | CMPSS_TRIPOUT_FILTER);
}

static void ppb_setup(const ppb_def_t *d)
{
    uint16_t hi, lo;
    limits_counts(d->ch, d->limit, &hi, &lo);

    ADC_setupPPB(d->base, (ADC_PPBNumber)d->ppb, (ADC_SOCNumber)d->soc);
    ADC_setPPBTripLimits(d->base, (ADC_PPBNumber)d->ppb, (int32_t)hi,
                         (d->bipolar != 0U) ? (int32_t)lo : 0L);
    ADC_enablePPBEvent(d->base, (ADC_PPBNumber)d->ppb,
                       (d->bipolar != 0U) ? (ADC_EVT_TRIPHI | ADC_EVT_TRIPLO) : ADC_EVT_TRIPHI);
    /* El evento se borra solo cuando la señal vuelve a la ventana; el
     * one-shot de la ePWM mantiene el disparo hasta el rearme.              */
    ADC_enablePPBEventCBCClear(d->base, (ADC_PPBNumber)d->ppb);
}

static void trip_add(XBAR_TripNum trip, XBAR_EPWMMuxConfig cfg, uint32_t mux_bit)
{
    XBAR_setEPWMMuxConfig(trip, cfg);
    XBAR_enableEPWMMux(trip, mux_bit);
}

void protect_init(void)
{
    uint16_t k;

    for (k = 0U; k < N_CMP; k++) { cmpss_setup(&s_cmp[k]); }
    for (k = 0U; k < N_PPB; k++) { ppb_setup(&s_ppb[k]); }

    /* Faults de driver -> Input X-BAR -> TRIP4 / TRIP5. Si una rama no tiene
     * pin no se habilita su mux (la entrada por defecto sería GPIO0 = PWM1A). */
    for (k = 0U; k < LEG_COUNT; k++)
    {
        if (s_fault_pin[k] != PIN_NONE)
        {
            XBAR_setInputPin(INPUTXBAR_BASE, s_fault_in[k], s_fault_pin[k]);
            trip_add((k < 4U) ? XBAR_TRIP4 : XBAR_TRIP5, s_fault_mux_cfg[k], s_fault_mux_bit[k]);
        }
    }

    /* TRIP4: conv.1 */
    trip_add(XBAR_TRIP4, XBAR_EPWM_MUX06_CMPSS4_CTRIPH_OR_L, XBAR_MUX06);   /* IM_1 */
    trip_add(XBAR_TRIP4, XBAR_EPWM_MUX09_ADCDEVT1,           XBAR_MUX09);   /* IM_2 */
    trip_add(XBAR_TRIP4, XBAR_EPWM_MUX00_ADCAEVT1,           XBAR_MUX00);   /* IM_3 */
#if (BOARD == BOARD_TYPHOON)
    trip_add(XBAR_TRIP4, XBAR_EPWM_MUX11_ADCDEVT2,           XBAR_MUX11);   /* neutro conv.1 por IM_DC_2 */
#else
    trip_add(XBAR_TRIP4, XBAR_EPWM_MUX02_ADCAEVT2,           XBAR_MUX02);   /* IM_4 */
#endif

    /* TRIP5: conv.2 */
    trip_add(XBAR_TRIP5, XBAR_EPWM_MUX00_CMPSS1_CTRIPH_OR_L, XBAR_MUX00);   /* IM_5 */
    trip_add(XBAR_TRIP5, XBAR_EPWM_MUX04_ADCAEVT3,           XBAR_MUX04);   /* IM_6 */
    trip_add(XBAR_TRIP5, XBAR_EPWM_MUX02_CMPSS2_CTRIPH_OR_L, XBAR_MUX02);   /* IM_7 */
    trip_add(XBAR_TRIP5, XBAR_EPWM_MUX06_ADCAEVT4,           XBAR_MUX06);   /* IM_8 */

    /* TRIP7: lado de continua, común a los dos convertidores */
#if (BOARD == BOARD_TYPHOON)
    trip_add(XBAR_TRIP7, XBAR_EPWM_MUX12_CMPSS7_CTRIPH,      XBAR_MUX12);   /* Vdc por el pin de IM_DC_1 */
#else
    trip_add(XBAR_TRIP7, XBAR_EPWM_MUX11_ADCDEVT2,           XBAR_MUX11);   /* IM_DC_2 */
    trip_add(XBAR_TRIP7, XBAR_EPWM_MUX08_CMPSS5_CTRIPH,      XBAR_MUX08);   /* VM_DC_1 */
    trip_add(XBAR_TRIP7, XBAR_EPWM_MUX01_ADCCEVT1,           XBAR_MUX01);   /* VM_DC_2 */
    trip_add(XBAR_TRIP7, XBAR_EPWM_MUX12_CMPSS7_CTRIPH_OR_L, XBAR_MUX12);   /* IM_DC_1 */
    trip_add(XBAR_TRIP7, XBAR_EPWM_MUX14_CMPSS8_CTRIPH_OR_L, XBAR_MUX14);   /* IM_DC_3 */
#endif

#if (DIN_EMERGENCY_STOP >= 0)
    {
        static const uint16_t din[DIG_IN_COUNT] = PINS_DIG_IN;
        if (din[DIN_EMERGENCY_STOP] != PIN_NONE)
        {
            XBAR_setInputPin(INPUTXBAR_BASE, XBAR_INPUT10, din[DIN_EMERGENCY_STOP]);
            trip_add(XBAR_TRIP7, XBAR_EPWM_MUX23_INPUTXBAR10, XBAR_MUX23);
        }
    }
#endif

    /* Sincronismo de PWM entre armarios */
    XBAR_setInputPin(INPUTXBAR_BASE, XBAR_INPUT5, PIN_SYNC_IN);
#if (EXT_SYNC_OUT == 1)
    SysCtl_setSyncOutputConfig(SYSCTL_SYNC_OUT_SRC_EPWM1SYNCOUT);
    XBAR_setOutputMuxConfig(OUTPUTXBAR_BASE, XBAR_OUTPUT1, XBAR_OUT_MUX14_EXTSYNCOUT);
    XBAR_enableOutputMux(OUTPUTXBAR_BASE, XBAR_OUTPUT1, XBAR_MUX14);
#endif
}

/* Diagnóstico: bit k = comparador/PPB k de las tablas activo ahora mismo
 * (bits 0..5 CMPSS, 8..14 PPB). Se guarda en el registro de fallos.         */
uint32_t protect_status(void)
{
    uint32_t s = 0UL;
    uint16_t k;
    for (k = 0U; k < N_CMP; k++)
    {
        if ((CMPSS_getStatus(s_cmp[k].base) & (CMPSS_STS_HI_FILTOUT | CMPSS_STS_LO_FILTOUT)) != 0U)
        {
            s |= (1UL << k);
        }
    }
    for (k = 0U; k < N_PPB; k++)
    {
        if (ADC_getPPBEventStatus(s_ppb[k].base, (ADC_PPBNumber)s_ppb[k].ppb) != 0U)
        {
            s |= (1UL << (8U + k));
        }
    }
    return s;
}
