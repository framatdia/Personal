/*============================================================================
 *  calib.c  -  Tablas de calibración por equipo (antes GAIN_xx / OFF_xx)
 *
 *  Sensibilidades nominales tomadas del código antiguo:
 *    corrientes AC  25 A/V  centradas en 1.5 V
 *    tensiones AC  234 V/V  centradas en 1.5 V
 *    VM_DC_1       288.6 V/V (0.211363 V/cuenta)      sin offset
 *    VM_DC_2        72.1 V/V (0.052841 V/cuenta)      sin offset
 *    corrientes DC  50 A/V  centradas en 1.5 V
 *  VERIFICAR con el acondicionamiento de la placa nueva antes de dar tensión.
 *
 *  Typhoon: escalar las salidas analógicas del HIL (HIL SCADA, AO scaling)
 *  para que den la MISMA tensión en el pin que la placa real; así la fila del
 *  Typhoon tiene gain = 1 y off = 0 y el control ve las mismas magnitudes.
 *
 *  Orden de los canales en cada fila (el de adc_ch_t, calib.h):
 *    IM_1..8, MV_1..8, VM_DC_1, VM_DC_2, IM_DC_1, IM_DC_2, IM_DC_3, SENS_1..3
 *
 *  EQUIPO NUEVO: añadir su DEV_xxx en app_config.h (y subir DEV_COUNT) y una fila
 *  al final de g_calib_table, en el mismo orden que los DEV_xxx. Empezar con
 *  CALIB_NOMINAL y sustituir cada canal por { sens, v_off, off, gain }.
 *===========================================================================*/
#include "calib.h"

#define I_AC        { 25.0f,   1.5f, 0.0f, 1.0f }
#define V_AC        { 234.0f,  1.5f, 0.0f, 1.0f }
#define V_DC1       { 288.5893f, 0.0f, 0.0f, 1.0f }
#define V_DC2       { 72.1468f,  0.0f, 0.0f, 1.0f }
#define I_DC        { 50.0f,   1.5f, 0.0f, 1.0f }
#define SENS        { 1.0f,    0.0f, 0.0f, 1.0f }

/* Fila nominal: sirve de punto de partida para cada armario nuevo */
#define CALIB_NOMINAL                                                         \
    {   I_AC, I_AC, I_AC, I_AC,  I_AC, I_AC, I_AC, I_AC,                      \
        V_AC, V_AC, V_AC, V_AC,  V_AC, V_AC, V_AC, V_AC,                      \
        V_DC1, V_DC2,  I_DC, I_DC, I_DC,  SENS, SENS, SENS }

const ch_calib_t g_calib_table[DEV_COUNT][CH_COUNT] =
{
    /* DEV_TYPHOON: nominal salvo IM_DC_1, que lleva la tensión de bus (el
     * HIL101 no tiene AO17..24, así que VM_DC_1 no se puede excitar), e
     * IM_DC_2, que lleva la corriente de neutro del conv.1: el puente R26 del
     * HIL DSP 180 une el pin de IM_4 (ADCINA1) a AI2 y no a AO2.              */
    {   I_AC, I_AC, I_AC, I_AC,  I_AC, I_AC, I_AC, I_AC,
        V_AC, V_AC, V_AC, V_AC,  V_AC, V_AC, V_AC, V_AC,
        V_DC1, V_DC2,  V_DC1, I_AC, I_DC,  SENS, SENS, SENS },

    /* DEV_ARMARIO_1: sustituir por los valores medidos. Formato por canal:
     * { sens, v_off, off, gain }. Ejemplo (ALLT1 antiguo, corriente fase A):
     * { 25.0f, 1.5f, -0.2f, 1.0116f }                                       */
    CALIB_NOMINAL,

    /* DEV_ARMARIO_2 */
    CALIB_NOMINAL,

    /* DEV_ARMARIO_3 */
    CALIB_NOMINAL,
};

/* Copia en RAM de la fila del equipo: es la que se usa y se puede retocar desde CCS
 * (los umbrales de protección por hardware se calculan sólo al arrancar)    */
ch_calib_t g_calib[CH_COUNT];

/* Qué canal del ADC es cada medida de cada convertidor: ia, ib, ic, in, va, vb, vc,
 * v4, vdc, vdc2. CH_NONE = no se mide (vale 0)                              */
const conv_ch_map_t g_conv_ch_map[2] =
{
#if (BOARD == BOARD_TYPHOON)
    /* HIL101 + HIL DSP 180: sólo hay 16 salidas analógicas (AO1..16), que
     * caen en IM_1..8, MV_1..6, IM_DC_1 e IM_DC_2. MV_7, MV_8, VM_DC_1/2,
     * IM_DC_3 y los sensores quedan al aire. AO2 no llega a IM_4 (puente R26
     * en posición AI2), así que el neutro del conv.1 entra por IM_DC_2.
     *   conv.1: IM_1..3, IM_DC_2 (AO16), MV_1..3   conv.2: IM_5..8, MV_4..6
     *   bus: pin de IM_DC_1 (AO15)   corriente de continua: no se mide       */
    { CH_IM_1, CH_IM_2, CH_IM_3, CH_IDC_2,  CH_MV_1, CH_MV_2, CH_MV_3, CH_NONE,
      CH_IDC_1, CH_NONE },
    { CH_IM_5, CH_IM_6, CH_IM_7, CH_IM_8,  CH_MV_4, CH_MV_5, CH_MV_6, CH_NONE,
      CH_IDC_1, CH_NONE },
#else
    /* Placa: conv.1 IM_1..4 / MV_1..4 (conector P6), conv.2 IM_5..8 / MV_5..8 (P5) */
    { CH_IM_1, CH_IM_2, CH_IM_3, CH_IM_4,  CH_MV_1, CH_MV_2, CH_MV_3, CH_MV_4,
      CH_VDC_1, CH_VDC_2 },
    { CH_IM_5, CH_IM_6, CH_IM_7, CH_IM_8,  CH_MV_5, CH_MV_6, CH_MV_7, CH_MV_8,
      CH_VDC_1, CH_VDC_2 },
#endif
};

/* Elige la fila del equipo. Sólo al arrancar */
void calib_init(uint32_t device)
{
    uint16_t k;
    if (device >= DEV_COUNT)
    {
        device = DEV_TYPHOON;
    }
    for (k = 0U; k < (uint16_t)CH_COUNT; k++)
    {
        g_calib[k] = g_calib_table[device][k];
    }
}

/* Inversa de la calibración: valor físico -> cuentas. Para los umbrales de trip */
uint16_t calib_to_counts(const ch_calib_t *c, float phys)
{
    float v, n;
    if ((c->gain == 0.0f) || (c->sens == 0.0f))
    {
        return 0U;
    }
    v = (phys / c->gain - c->off) / c->sens + c->v_off;
    n = v / ADC_LSB_V;
    if (n < 0.0f)    { n = 0.0f; }
    if (n > 4095.0f) { n = 4095.0f; }
    return (uint16_t)(n + 0.5f);
}
