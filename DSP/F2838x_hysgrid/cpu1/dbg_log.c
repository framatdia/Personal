/*============================================================================
 *  dbg_log.c  -  Registrador de transitorios de CPU1 (sólo depuración)
 *
 *  Guarda DBG_LOG_CH canales float x DBG_LOG_LEN muestras en GS RAM, a
 *  20 kHz / g_log.dec. Los canales son punteros que se pueden cambiar desde
 *  CCS (o DSS) con el registrador parado.
 *
 *  Uso:  g_log.arm = 1  -> espera el disparo y registra una vez
 *        g_log.trig     -> 0: ya;  1: conv.1 pasa a RUN;  2: conv.2 pasa a RUN;
 *                          3: algún convertidor pasa a FAULT
 *        g_log.done = 1 -> datos listos en g_log_data[muestra][canal]
 *
 *  Desde CCS: Tools > Graph > Single Time, dirección &g_log_data[0][k] para el
 *  canal k, 1000 puntos, incremento de índice 8, 32-bit float y frecuencia de
 *  muestreo 20000/g_log.dec. Cambiar un canal:
 *        g_log.src[3] = &g_ctx1.mon.vrms[0]     (cualquier float de CPU1)
 *  Del conv.2 sólo se ve lo que CPU2 publica: g_ipc_c2_c1.mon.xxx
 *===========================================================================*/
#include "cpu1.h"

extern conv_meas_t g_meas1;
extern conv_duty_t g_duty1;

typedef struct
{
    uint16_t arm;           /* 1: esperar el disparo                        */
    uint16_t trig;          /* suceso que dispara (arriba)                  */
    uint16_t dec;           /* 1 muestra de cada dec ciclos de 50 us        */
    uint16_t active;        /* 1: registrando                               */
    uint16_t done;          /* 1: registro completo                         */
    uint16_t n;             /* muestras guardadas                           */
    uint16_t cnt;           /* ciclos desde la última muestra               */
    uint16_t rsvd;
    const volatile float *src[DBG_LOG_CH];  /* variable de cada canal       */
} dbg_log_t;

volatile dbg_log_t g_log;

#pragma DATA_SECTION(g_log_data, "DBG_LOG")
volatile float g_log_data[DBG_LOG_LEN][DBG_LOG_CH];

static uint16_t s_st1, s_st2;

void dbg_log_init(void)
{
    g_log.arm = 0U;  g_log.trig = 1U;  g_log.dec = 2U;
    g_log.active = 0U;  g_log.done = 0U;  g_log.n = 0U;  g_log.cnt = 0U;
    g_log.src[0] = &g_ctx1.id;
    g_log.src[1] = &g_ctx1.iq;
    g_log.src[2] = &g_ctx1.vd;
    g_log.src[3] = &g_ctx1.vq;
    g_log.src[4] = &g_ctx1.mon.p;
    g_log.src[5] = &g_ctx1.mon.q;
    g_log.src[6] = &g_ctx1.mon.omega;
    g_log.src[7] = &g_meas1.vdc;
    s_st1 = CS_OFF;
    s_st2 = CS_OFF;
}

#pragma CODE_SECTION(dbg_log_step, ".TI.ramfunc")
void dbg_log_step(void)
{
    const uint16_t st1 = g_fsm1.state;
    const uint16_t st2 = g_ipc_c2_c1.state;
    uint16_t hit = 0U, k;

    if (g_log.arm != 0U)
    {
        switch (g_log.trig)
        {
        case 0U:  hit = 1U; break;
        case 1U:  hit = (uint16_t)((st1 == CS_RUN) && (s_st1 != CS_RUN)); break;
        case 2U:  hit = (uint16_t)((st2 == CS_RUN) && (s_st2 != CS_RUN)); break;
        default:  hit = (uint16_t)(((st1 == CS_FAULT) && (s_st1 != CS_FAULT)) ||
                                   ((st2 == CS_FAULT) && (s_st2 != CS_FAULT))); break;
        }
        if (hit != 0U)
        {
            g_log.arm = 0U;  g_log.done = 0U;  g_log.n = 0U;  g_log.cnt = 0U;
            g_log.active = 1U;
        }
    }
    s_st1 = st1;
    s_st2 = st2;

    if (g_log.active != 0U)
    {
        if (g_log.cnt == 0U)
        {
            volatile float *p = &g_log_data[g_log.n][0];
            for (k = 0U; k < DBG_LOG_CH; k++)
            {
                p[k] = *g_log.src[k];
            }
            g_log.n++;
            if (g_log.n >= DBG_LOG_LEN)
            {
                g_log.active = 0U;
                g_log.done   = 1U;
            }
        }
        g_log.cnt++;
        if (g_log.cnt >= g_log.dec)
        {
            g_log.cnt = 0U;
        }
    }
}
