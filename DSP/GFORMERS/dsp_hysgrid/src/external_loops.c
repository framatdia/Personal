#include "DSP2833x_Device.h"
#include "DSP2833x_Examples.h"
#include "type_structs.h"

#pragma CODE_SECTION (primary_pf,"ramfuncs")

double primary_pf(double omega_in)
{
    double p=0.0;
    double inc_omega;

    inc_omega = omega_base - omega_in;

    //p = K_pfr*inc_omega*5e-5;

    if (inc_omega >= 0)
    {
        if (inc_omega >= DB_pfr*omega_base)
        {p = K_pfr*inc_omega*5e-5;}
    }
    else
    {
        if (inc_omega <= -DB_pfr*omega_base)
        {p = K_pfr*inc_omega*5e-5;}
    }

    return p;
}

#pragma CODE_SECTION (primary_qv,"ramfuncs")

double primary_qv(double v_rms)
{
    double q=0.0;
    double inc_v;
    static double v_rms_ant = 52900.0;


    v_rms=v_rms*0.02+v_rms_ant*0.98; // 2.4 ms
    v_rms_ant = v_rms;


    inc_v = 230.0 - v_rms*0.004347826086957;

    //Banda muerta
    if (inc_v >= 0)
    {
        q=0.0;
        if (inc_v >= DB_pvc*230.0)
        {q = K_pvc*(inc_v-DB_pvc*230.0)*5e-5;}
    }
    else
    {
        q=0.0;
        if (inc_v <= -DB_pvc*230.0)
        {q = K_pvc*(inc_v+DB_pvc*230.0)*5e-5;}
    }

    //Saturación
    if (q >= ST_pvc)
    {
        q = ST_pvc;
    }
    if (q <= (-1)*ST_pvc)
    {
        q = (-1)*ST_pvc;
    }



    return q;
}

