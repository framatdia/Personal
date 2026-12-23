/*============================================================================
 *  eth_comm.h  -  Ethernet del armario: órdenes y estado por UDP (CM + lwIP)
 *
 *  Orden (maestro -> armario, puerto ETH_PORT_CMD), 68 bytes, little-endian:
 *     u32 magic = ETH_MAGIC_CMD, u32 seq, u32 flags (CMF_xxx), u32 modo[2],
 *     f32 P[2] (pu), Q[2] (pu), id[2] (A), iq[2] (A), Vdc*, eta_ol, vd*, vq*
 *  Estado (armario -> maestro, ETH_PORT_STATUS), cada ETH_TX_PERIOD_MS: ver
 *  eth_status_t.
 *
 *  Prioridad: el CAN manda. Mientras lleguen consignas CAN (última hace menos
 *  de ETH_CAN_PRIORITY_MS) las órdenes UDP se cuentan pero no se aplican.
 *===========================================================================*/
#ifndef ETH_COMM_H
#define ETH_COMM_H

#include <stdint.h>

#define ETH_MAGIC_CMD           0x48594744UL    /* "HYGD" */
#define ETH_MAGIC_STATUS        0x48595354UL    /* "HYST" */
#define ETH_CAN_PRIORITY_MS     500U

/* Los dos extremos tienen que coincidir byte a byte: si se añade un campo, cambiarlo
 * también en el maestro (y en tests/hil/build_models.py). Sólo tipos de 32 bits */
typedef struct
{
    uint32_t magic, seq, flags, mode[2];
    float    p[2], q[2], id[2], iq[2];
    float    vdc_ref, eta_ol, vd_ref, vq_ref;
} eth_cmd_t;

/* vrms e irms: conv.1 a, b, c y conv.2 a, b, c. freq en Hz, p en W, q en var */
typedef struct
{
    uint32_t magic, count, heartbeat, cmd_seq, src;
    uint32_t state[2], fault[2], not_ready[2], mode[2];
    uint32_t din;
    float    p[2], q[2], freq[2];
    float    vrms[6], irms[6];
    float    vdc, idc;
} eth_status_t;

/* Diagnóstico */
extern volatile uint32_t g_eth_phy_id, g_eth_phy_addr, g_eth_link, g_eth_speed100, g_eth_fdx;
extern volatile uint32_t g_eth_rx, g_eth_tx, g_eth_tx_err, g_eth_bad, g_eth_ignored;

void eth_comm_init(void);
void eth_comm_poll(void);           /* en cada vuelta del bucle principal     */
void eth_comm_tick_1ms(uint32_t ms);

#endif /* ETH_COMM_H */
