/*============================================================================
 *  calib.h  -  Canales analógicos y calibración por equipo
 *
 *  Valor físico = ((cuentas * LSB - v_off) * sens + off) * gain
 *     LSB   = 3.0 V / 4096 (ADC de 12 bits, referencia externa REF2930)
 *     sens  = unidades físicas por voltio en el pin (acondicionamiento)
 *     v_off = tensión del pin para valor físico 0 (1.5 V en señales bipolares)
 *     off, gain = corrección fina de cada equipo (antes OFF_xx / GAIN_xx)
 *
 *  Es exactamente la fórmula del código antiguo:
 *     I_a = ((ADC*0.000732421875 - 1.5)*25 + OFF_IA)*GAIN_IA
 *===========================================================================*/
#ifndef CALIB_H
#define CALIB_H

#include <stdint.h>
#include "app_config.h"

#define ADC_LSB_V   (3.0f / 4096.0f)

/* Canales analógicos (nombres del esquemático, hoja 11) */
typedef enum
{
    CH_IM_1 = 0, CH_IM_2, CH_IM_3, CH_IM_4,      /* corrientes AC conv.1       */
    CH_IM_5,     CH_IM_6, CH_IM_7, CH_IM_8,      /* corrientes AC conv.2       */
    CH_MV_1,     CH_MV_2, CH_MV_3, CH_MV_4,      /* tensiones AC conv.1        */
    CH_MV_5,     CH_MV_6, CH_MV_7, CH_MV_8,      /* tensiones AC conv.2        */
    CH_VDC_1,    CH_VDC_2,                       /* VM_DC_1, VM_DC_2           */
    CH_IDC_1,    CH_IDC_2, CH_IDC_3,             /* IM_DC_1..3                 */
    CH_SENS_1,   CH_SENS_2, CH_SENS_3,           /* Sensor 1..3 (lentos)       */
    CH_COUNT,
    CH_NONE = CH_COUNT                           /* magnitud sin canal: vale 0 */
} adc_ch_t;

typedef struct
{
    float sens;
    float v_off;
    float off;
    float gain;
} ch_calib_t;

/* Tabla de calibraciones: una fila por equipo (índice = DEVICE) */
extern const ch_calib_t g_calib_table[DEV_COUNT][CH_COUNT];

/* Calibración activa (copia en RAM de la fila del equipo; se puede retocar
 * en caliente desde CCS o, más adelante, cargar desde la flash SPI).       */
extern ch_calib_t g_calib[CH_COUNT];

void calib_init(uint32_t device);

static inline float calib_apply(const ch_calib_t *c, uint16_t raw)
{
    return (((float)raw * ADC_LSB_V - c->v_off) * c->sens + c->off) * c->gain;
}

/* Inversa: valor físico -> cuentas (para umbrales de CMPSS y PPB) */
uint16_t calib_to_counts(const ch_calib_t *c, float phys);

/*--------------------------------------------------------------------------
 * Asignación de canales a las magnitudes de cada convertidor.
 * PENDIENTE DE CONFIRMAR con el esquemático (ARQUITECTURA §7, punto 11):
 * qué MV_x es tensión de condensador / red y qué IM_x es lado convertidor.
 *------------------------------------------------------------------------*/
typedef struct
{
    uint16_t ia, ib, ic, in;    /* corrientes de fase y neutro            */
    uint16_t va, vb, vc, v4;    /* 3 tensiones de fase + 4ª medida        */
    uint16_t vdc, vdc2;         /* bus de continua y 2ª medida de continua */
} conv_ch_map_t;

extern const conv_ch_map_t g_conv_ch_map[2];

#endif /* CALIB_H */
