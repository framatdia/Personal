/*============================================================================
 *  main_cm.c  -  CM (Cortex-M4, 125 MHz): comunicaciones
 *
 *  - CAN-A (DCAN, asignado al CM por CPU1): consignas y estado.
 *  - Ethernet (EMAC + PHY KSZ8041 en la placa, DP83822 en la controlCARD):
 *    las mismas consignas y estado por UDP (eth_comm.c, lwIP). El CAN manda.
 *
 *  El CM no tiene tareas de tiempo real: todo es un bucle de sondeo con base
 *  de tiempos de 1 ms (SysTick).
 *===========================================================================*/
#include <string.h>
#include "cm.h"
#include "ipc_shared.h"
#include "can_proto.h"
#include "eth_comm.h"

/* Memoria compartida con CPU1 (secciones del 2838x_FLASH_lnk_cm.cmd) */
#pragma DATA_SECTION(g_ipc_cm_c1, "MSGRAM_APP_CM_C1")
volatile ipc_cm_c1_t g_ipc_cm_c1;
#pragma DATA_SECTION(g_ipc_c1_cm, "MSGRAM_APP_C1_CM")
volatile ipc_c1_cm_t g_ipc_c1_cm;

volatile uint32_t g_cm_ms;

#define SYSTICK_1MS     (CM_CLK_FREQ / 1000U)

static uint16_t tick_1ms(void)
{
    static uint32_t last = 0U;
    const uint32_t now = SYSTICK_getCurrentValue();   /* cuenta hacia abajo */
    const uint16_t wrapped = (uint16_t)(now > last);
    last = now;
    return wrapped;
}

int main(void)
{
    uint32_t next_tx = 0U;

    CM_init();
    memset((void *)&g_ipc_cm_c1, 0, sizeof(g_ipc_cm_c1));

    SYSTICK_setPeriod(SYSTICK_1MS);
    SYSTICK_enableCounter();

    can_proto_init();
    eth_comm_init();

    for (;;)
    {
        can_proto_poll_rx();
        eth_comm_poll();

        if (tick_1ms() != 0U)
        {
            g_cm_ms++;
            if (g_cm_ms >= next_tx)
            {
                next_tx = g_cm_ms + CAN_TX_PERIOD_MS;
                can_proto_service();
                can_proto_send_status();
            }
            eth_comm_tick_1ms(g_cm_ms);
        }
    }
}
