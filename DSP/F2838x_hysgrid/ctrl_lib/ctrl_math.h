/*============================================================================
 *  ctrl_math.h  -  Utilidades matemáticas en float
 *
 *  En C28x, con --float_support=fpu64 --tmu_support=tmu0 --fp_mode=relaxed,
 *  sinf/cosf/sqrtf/atan2f se convierten en instrucciones de la TMU.
 *  OJO: en EABI "double" es de 64 bits. Usar siempre float y sufijo "f".
 *===========================================================================*/
#ifndef CTRL_MATH_H
#define CTRL_MATH_H

#include <math.h>

#define M_2PI_F         6.283185307f
#define M_PI_F          3.141592654f
#define INV_SQRT3_F     0.577350269f
#define SQRT3_2_F       0.866025404f
#define TWO_THIRDS_F    0.666666667f
#define ONE_THIRD_F     0.333333333f

static inline float satf(float x, float lo, float hi)
{
    return (x > hi) ? hi : ((x < lo) ? lo : x);
}

static inline float wrap_2pi(float th)
{
    if (th >= M_2PI_F) { th -= M_2PI_F; }
    else if (th < 0.0f) { th += M_2PI_F; }
    return th;
}

/* Rampa: avanza x hacia ref con pendiente máxima step por llamada */
static inline float ramp_to(float x, float ref, float step)
{
    float d = ref - x;
    if (d > step)  { return x + step; }
    if (d < -step) { return x - step; }
    return ref;
}

/* Clarke amplitud-invariante (igual que el código antiguo) */
static inline void clarke(float a, float b, float c, float *al, float *be)
{
    *al = TWO_THIRDS_F * a - ONE_THIRD_F * (b + c);
    *be = INV_SQRT3_F * (b - c);
}

static inline void park(float al, float be, float s, float c, float *d, float *q)
{
    *d =  al * c + be * s;
    *q = -al * s + be * c;
}

static inline void park_inv(float d, float q, float s, float c, float *al, float *be)
{
    *al = d * c - q * s;
    *be = d * s + q * c;
}

static inline void clarke_inv(float al, float be, float *a, float *b, float *c)
{
    *a = al;
    *b = -0.5f * al + SQRT3_2_F * be;
    *c = -0.5f * al - SQRT3_2_F * be;
}

#endif /* CTRL_MATH_H */
