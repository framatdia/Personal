/*============================================================================
 *  cpu1_adc.c  -  Los 4 ADC (12 bits, referencia externa de 3.0 V)
 *
 *  SOC de control, disparados por ePWM1 SOCA (CTR = 0 y CTR = PRD, 20 kHz):
 *
 *        | ADC-A        | ADC-B       | ADC-C         | ADC-D
 *   SOC0 | IM_3  (A0)   | MV_1 (B0)   | IM_1 (ch14)   | IM_2 (ch15)
 *   SOC1 | IM_4  (A1)   | MV_2 (B1)   | VM_DC_1 (C4)  | IM_DC_1 (D0)
 *   SOC2 | IM_5  (A2)   | MV_3 (B2)   | VM_DC_2 (C5)  | IM_DC_2 (D1)
 *   SOC3 | IM_6  (A3)   | MV_4 (B3)   | MV_7 (C2)     | IM_DC_3 (D2)
 *   SOC4 | IM_7  (A4)   | MV_5 (B4)   | MV_8 (C3)     | Sensor 1 (D3) lenta
 *   SOC5 | IM_8  (A5)   | MV_6 (B5)   |               | Sensor 2 (D4) lenta
 *   SOC6 |              |             |               | Sensor 3 (D5) lenta
 *
 *  Las lentas las dispara el CPU-Timer0 (1 kHz) con prioridad round-robin,
 *  por debajo de las de control.
 *
 *  Al acabar la última SOC de control de cada ADC:
 *    - ADCINT2 de ese ADC dispara su canal de DMA (CH1 = A ... CH4 = D), que
 *      copia sus resultados a g_adc_dma[] en GS0 sin intervención de la CPU;
 *    - ADCINT1 de ADC-A (fin de SOC5, la última de todas) lanza la ISR de
 *      control, que sólo lee g_adc_dma[].
 *  La ISR entra a la vez que termina el DMA. Para no leer nunca datos del
 *  ciclo anterior, al acabar de leer marca la última palabra de cada bloque
 *  con DMA_EMPTY (imposible en un ADC de 12 bits) y en el ciclo siguiente
 *  espera, con límite, a que el DMA la haya sobrescrito.
 *===========================================================================*/
#include "driverlib.h"
#include "device.h"
#include "cpu1.h"

#define ACQ_SYSCLK      20U     /* ventana de muestreo: 100 ns (>= 75 ns) */

/*--- DMA: resultados de cada ADC -> GS0 ------------------------------------*/
#define N_ADC           4U
#define DMA_MAX_SOC     6U
#define DMA_EMPTY       0xFFFFU
#define DMA_WAIT_MAX    100U    /* vueltas; si se agota, g_dma_late++         */

#pragma DATA_SECTION(g_adc_dma, "DMA_ADC")
#pragma DATA_ALIGN(g_adc_dma, 2)
volatile uint16_t g_adc_dma[N_ADC][DMA_MAX_SOC];
volatile uint32_t g_dma_late;
volatile uint32_t g_dma_wait_max;

typedef struct
{
    uint32_t    adc;
    uint32_t    res;
    uint32_t    dma;
    DMA_Trigger trig;
    uint16_t    last_soc;       /* última SOC de control: dispara el DMA      */
    uint16_t    words;          /* par: el DMA copia de 32 en 32 bits         */
} adc_dma_t;

static const adc_dma_t s_dma[N_ADC] =
{
    { ADCA_BASE, ADCARESULT_BASE, DMA_CH1_BASE, DMA_TRIGGER_ADCA2, 5U, 6U },
    { ADCB_BASE, ADCBRESULT_BASE, DMA_CH2_BASE, DMA_TRIGGER_ADCB2, 5U, 6U },
    { ADCC_BASE, ADCCRESULT_BASE, DMA_CH3_BASE, DMA_TRIGGER_ADCC2, 4U, 6U },
    { ADCD_BASE, ADCDRESULT_BASE, DMA_CH4_BASE, DMA_TRIGGER_ADCD2, 3U, 4U },
};

typedef struct
{
    uint32_t base;
    uint32_t res;
    uint16_t soc;
    uint16_t chan;
    uint16_t ch;        /* adc_ch_t */
    uint16_t adc;       /* fila de g_adc_dma */
} soc_def_t;

static const soc_def_t s_fast[] =
{
    { ADCA_BASE, ADCARESULT_BASE, 0U, ADC_CH_ADCIN0,  CH_IM_3, 0U },
    { ADCA_BASE, ADCARESULT_BASE, 1U, ADC_CH_ADCIN1,  CH_IM_4, 0U },
    { ADCA_BASE, ADCARESULT_BASE, 2U, ADC_CH_ADCIN2,  CH_IM_5, 0U },
    { ADCA_BASE, ADCARESULT_BASE, 3U, ADC_CH_ADCIN3,  CH_IM_6, 0U },
    { ADCA_BASE, ADCARESULT_BASE, 4U, ADC_CH_ADCIN4,  CH_IM_7, 0U },
    { ADCA_BASE, ADCARESULT_BASE, 5U, ADC_CH_ADCIN5,  CH_IM_8, 0U },

    { ADCB_BASE, ADCBRESULT_BASE, 0U, ADC_CH_ADCIN0,  CH_MV_1, 1U },
    { ADCB_BASE, ADCBRESULT_BASE, 1U, ADC_CH_ADCIN1,  CH_MV_2, 1U },
    { ADCB_BASE, ADCBRESULT_BASE, 2U, ADC_CH_ADCIN2,  CH_MV_3, 1U },
    { ADCB_BASE, ADCBRESULT_BASE, 3U, ADC_CH_ADCIN3,  CH_MV_4, 1U },
    { ADCB_BASE, ADCBRESULT_BASE, 4U, ADC_CH_ADCIN4,  CH_MV_5, 1U },
    { ADCB_BASE, ADCBRESULT_BASE, 5U, ADC_CH_ADCIN5,  CH_MV_6, 1U },

    { ADCC_BASE, ADCCRESULT_BASE, 0U, ADC_CH_ADCIN14, CH_IM_1, 2U },
    { ADCC_BASE, ADCCRESULT_BASE, 1U, ADC_CH_ADCIN4,  CH_VDC_1, 2U },
    { ADCC_BASE, ADCCRESULT_BASE, 2U, ADC_CH_ADCIN5,  CH_VDC_2, 2U },
    { ADCC_BASE, ADCCRESULT_BASE, 3U, ADC_CH_ADCIN2,  CH_MV_7, 2U },
    { ADCC_BASE, ADCCRESULT_BASE, 4U, ADC_CH_ADCIN3,  CH_MV_8, 2U },

    { ADCD_BASE, ADCDRESULT_BASE, 0U, ADC_CH_ADCIN15, CH_IM_2, 3U },
    { ADCD_BASE, ADCDRESULT_BASE, 1U, ADC_CH_ADCIN0,  CH_IDC_1, 3U },
    { ADCD_BASE, ADCDRESULT_BASE, 2U, ADC_CH_ADCIN1,  CH_IDC_2, 3U },
    { ADCD_BASE, ADCDRESULT_BASE, 3U, ADC_CH_ADCIN2,  CH_IDC_3, 3U },
};
#define N_FAST  (sizeof(s_fast) / sizeof(s_fast[0]))

static const soc_def_t s_slow[] =
{
    { ADCD_BASE, ADCDRESULT_BASE, 4U, ADC_CH_ADCIN3, CH_SENS_1, 3U },
    { ADCD_BASE, ADCDRESULT_BASE, 5U, ADC_CH_ADCIN4, CH_SENS_2, 3U },
    { ADCD_BASE, ADCDRESULT_BASE, 6U, ADC_CH_ADCIN5, CH_SENS_3, 3U },
};
#define N_SLOW  (sizeof(s_slow) / sizeof(s_slow[0]))

/* Un canal de DMA por ADC: una ráfaga por disparo, recarga automática */
static void dma_init(void)
{
    uint16_t k, j;

    DMA_initController();
    DMA_setEmulationMode(DMA_EMULATION_FREE_RUN);

    for (k = 0U; k < N_ADC; k++)
    {
        const adc_dma_t *d = &s_dma[k];
        for (j = 0U; j < DMA_MAX_SOC; j++)
        {
            g_adc_dma[k][j] = DMA_EMPTY;
        }
        DMA_configAddresses(d->dma, (const void *)&g_adc_dma[k][0], (const void *)d->res);
        DMA_configBurst(d->dma, d->words, 2, 2);
        DMA_configTransfer(d->dma, 1UL, 0, 0);
        DMA_configMode(d->dma, d->trig, DMA_CFG_ONESHOT_DISABLE | DMA_CFG_CONTINUOUS_ENABLE |
                                        DMA_CFG_SIZE_32BIT);
        DMA_disableInterrupt(d->dma);
        DMA_clearTriggerFlag(d->dma);
        DMA_enableTrigger(d->dma);

        /* ADCINT2 en modo continuo: no hay que borrar el flag en cada ciclo */
        ADC_setInterruptSource(d->adc, ADC_INT_NUMBER2, (ADC_SOCNumber)d->last_soc);
        ADC_enableContinuousMode(d->adc, ADC_INT_NUMBER2);
        ADC_enableInterrupt(d->adc, ADC_INT_NUMBER2);
        ADC_clearInterruptStatus(d->adc, ADC_INT_NUMBER2);

        DMA_startChannel(d->dma);
    }
}

static void adc_module_init(uint32_t base)
{
    ADC_setPrescaler(base, ADC_CLK_DIV_4_0);                /* ADCCLK 50 MHz */
    ADC_setMode(base, ADC_RESOLUTION_12BIT, ADC_MODE_SINGLE_ENDED);
    ADC_setInterruptPulseMode(base, ADC_PULSE_END_OF_CONV);
    ADC_enableConverter(base);
}

void adc_init(void)
{
    uint16_t k;

    adc_module_init(ADCA_BASE);
    adc_module_init(ADCB_BASE);
    adc_module_init(ADCC_BASE);
    adc_module_init(ADCD_BASE);
    DEVICE_DELAY_US(1000U);

    for (k = 0U; k < N_FAST; k++)
    {
        ADC_setupSOC(s_fast[k].base, (ADC_SOCNumber)s_fast[k].soc,
                     ADC_TRIGGER_EPWM1_SOCA, (ADC_Channel)s_fast[k].chan, ACQ_SYSCLK);
    }
    for (k = 0U; k < N_SLOW; k++)
    {
        ADC_setupSOC(s_slow[k].base, (ADC_SOCNumber)s_slow[k].soc,
                     ADC_TRIGGER_CPU1_TINT0, (ADC_Channel)s_slow[k].chan, ACQ_SYSCLK);
    }

    /* Las SOC de control con prioridad alta: siempre en orden y primero */
    ADC_setSOCPriority(ADCA_BASE, ADC_PRI_THRU_SOC5_HIPRI);
    ADC_setSOCPriority(ADCB_BASE, ADC_PRI_THRU_SOC5_HIPRI);
    ADC_setSOCPriority(ADCC_BASE, ADC_PRI_THRU_SOC4_HIPRI);
    ADC_setSOCPriority(ADCD_BASE, ADC_PRI_THRU_SOC3_HIPRI);

    /* ADCINT1 de ADC-A al terminar SOC5 -> ISR de control */
    ADC_setInterruptSource(ADCA_BASE, ADC_INT_NUMBER1, ADC_SOC_NUMBER5);
    ADC_enableInterrupt(ADCA_BASE, ADC_INT_NUMBER1);
    ADC_clearInterruptStatus(ADCA_BASE, ADC_INT_NUMBER1);

    calib_init(DEVICE);
    dma_init();
}

#ifdef __TMS320C28XX__
__attribute__((ramfunc))
#endif
void adc_read_fast(void)
{
    uint16_t k, raw;
    uint16_t n = 0U;

    /* Fin del DMA de este ciclo (lo normal es que ya haya acabado) */
    for (k = 0U; k < N_ADC; k++)
    {
        while ((g_adc_dma[k][s_dma[k].words - 1U] == DMA_EMPTY) && (n < DMA_WAIT_MAX))
        {
            n++;
        }
    }
    if (n >= DMA_WAIT_MAX)  { g_dma_late++; }
    if (n > g_dma_wait_max) { g_dma_wait_max = n; }

    for (k = 0U; k < N_FAST; k++)
    {
        raw = g_adc_dma[s_fast[k].adc][s_fast[k].soc];
        g_raw[s_fast[k].ch]  = raw;
        g_phys[s_fast[k].ch] = calib_apply(&g_calib[s_fast[k].ch], raw);
    }

    for (k = 0U; k < N_ADC; k++)
    {
        g_adc_dma[k][s_dma[k].words - 1U] = DMA_EMPTY;
    }
}

void adc_read_slow(void)
{
    uint16_t k, raw;
    for (k = 0U; k < N_SLOW; k++)
    {
        raw = ADC_readResult(s_slow[k].res, (ADC_SOCNumber)s_slow[k].soc);
        g_raw[s_slow[k].ch]  = raw;
        g_phys[s_slow[k].ch] = calib_apply(&g_calib[s_slow[k].ch], raw);
    }
}

#ifdef __TMS320C28XX__
__attribute__((ramfunc))
#endif
void adc_fill_meas(uint16_t conv, conv_meas_t *m)
{
    const conv_ch_map_t *c = &g_conv_ch_map[conv];
    m->ia   = g_phys[c->ia];
    m->ib   = g_phys[c->ib];
    m->ic   = g_phys[c->ic];
    m->in   = g_phys[c->in];
    m->va   = g_phys[c->va];
    m->vb   = g_phys[c->vb];
    m->vc   = g_phys[c->vc];
    m->v4   = g_phys[c->v4];
    m->vdc  = g_phys[c->vdc];
    m->vdc2 = g_phys[c->vdc2];
}
