/*============================================================================
 *  conv_fsm.c  -  Máquina de estados de un convertidor
 *
 *    OFF --(habilitado, sin fallo externo)--> READY --(marcha y permiso)--> RUN
 *     ^                                         ^                            |
 *     |                                         +------(marcha = 0)----------+
 *     +--(reset, con marcha = 0)-- FAULT <------------(cualquier fallo)------+
 *
 *  Sólo en RUN está liberada la PWM. En READY no se dispara: si algo impide
 *  arrancar, not_ready dice qué (código FAULT_xxx) y se espera.
 *  Por eso la orden de marcha puede darse antes de que haya tensión.
 *===========================================================================*/
#include "conv_fsm.h"
#include "drv_pwm.h"
#include "ctrl_types.h"

void conv_fsm_init(conv_fsm_t *f, uint16_t conv)
{
    f->conv      = conv;
    f->state     = CS_OFF;
    f->fault     = FAULT_NONE;
    f->not_ready = FAULT_NONE;
    f->n_trips   = 0UL;
}

/* Para la PWM y deja anotado el motivo. fault se conserva hasta el rearme */
static void go_fault(conv_fsm_t *f, uint16_t code)
{
    pwm_conv_trip(f->conv);
    f->fault = code;
    f->state = CS_FAULT;
    f->n_trips++;
}

/* Un paso por ciclo de control. Fallos, por orden de prioridad:
 *   pwm_conv_hw_trip  la PWM ya está parada por hardware (código 9)
 *   ext_fault         lo decide el supervisor: seta, comunicaciones, CPU2
 *   sw_fault          lo que devuelve ctrl_step
 * Devuelve 1 si el convertidor está en marcha.                              */
#ifdef __TMS320C28XX__
__attribute__((ramfunc))
#endif
uint16_t conv_fsm_step(conv_fsm_t *f, uint16_t cmd, uint16_t sw_fault,
                       uint16_t ext_fault, uint32_t fsm_bypass, uint32_t wires)
{
    const uint16_t en  = (uint16_t)((cmd & CMD_ENABLE) != 0U);
    const uint16_t run = (uint16_t)(((cmd & CMD_RUN) != 0U) && (en != 0U));

    if (fsm_bypass != 0U)
    {
        sw_fault = FAULT_NONE;      /* sólo para pruebas en el HIL */
    }

    switch (f->state)
    {
    case CS_OFF:
        if ((en != 0U) && (ext_fault == FAULT_NONE))
        {
            f->state = CS_READY;
        }
        break;

    case CS_READY:
        f->not_ready = (ext_fault != FAULT_NONE) ? ext_fault : sw_fault;
        if ((en == 0U) || (ext_fault != FAULT_NONE))
        {
            f->state = CS_OFF;
        }
        else if ((run != 0U) && (sw_fault == FAULT_NONE))
        {
            pwm_conv_release(f->conv, wires);
            f->state = CS_RUN;
        }
        else
        {
            /* esperando orden de marcha o permiso */
        }
        break;

    case CS_RUN:
        if (pwm_conv_hw_trip(f->conv) != 0U)
        {
            go_fault(f, FAULT_HW_TRIP);
        }
        else if (ext_fault != FAULT_NONE)
        {
            go_fault(f, ext_fault);
        }
        else if (sw_fault != FAULT_NONE)
        {
            go_fault(f, sw_fault);
        }
        else if (run == 0U)
        {
            pwm_conv_trip(f->conv);
            f->state = (en != 0U) ? CS_READY : CS_OFF;
        }
        else
        {
            /* en marcha */
        }
        break;

    case CS_FAULT:
    default:
        if (((cmd & CMD_RESET) != 0U) && (run == 0U))
        {
            f->fault = FAULT_NONE;
            f->state = CS_OFF;
        }
        break;
    }

    return (uint16_t)(f->state == CS_RUN);
}
