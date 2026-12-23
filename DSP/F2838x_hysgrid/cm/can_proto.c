/*============================================================================
 *  can_proto.c  -  Protocolo CAN (ver can_proto.h)
 *
 *  Cada trama usa un objeto de mensaje fijo del DCAN (OBJ_xxx). Para una trama
 *  nueva: identificador en can_proto.h, objeto libre aquí, su alta en
 *  can_proto_init() y leerla en can_proto_poll_rx() o escribirla en
 *  can_proto_send_status(). Todo se ejecuta en el bucle de fondo del CM.
 *===========================================================================*/
#include "cm.h"
#include "ipc_shared.h"
#include "can_proto.h"

extern volatile ipc_cm_c1_t g_ipc_cm_c1;
extern volatile ipc_c1_cm_t g_ipc_c1_cm;
extern volatile uint32_t    g_cm_ms;

volatile uint32_t g_can_last_rx_ms;
volatile uint32_t g_can_rx_total;
volatile uint32_t g_can_tec, g_can_rec;     /* contadores de error del DCAN  */

/* Objetos de mensaje */
#define OBJ_CMD     1U
#define OBJ_REF1    2U
#define OBJ_REF2    3U
#define OBJ_AUX     4U
#define OBJ_ST      9U
#define OBJ_M1      10U
#define OBJ_M2      11U
#define OBJ_DC      12U

/* Entero de 16 bits con signo, little-endian, a partir del byte k */
static int16_t rd_i16(const uint8_t *d, uint32_t k)
{
    return (int16_t)((uint16_t)d[k] | ((uint16_t)d[k + 1U] << 8));
}

/* v * scale como entero de 16 bits con signo, saturado */
static void wr_i16(uint8_t *d, uint32_t k, float v, float scale)
{
    float x = v * scale;
    int32_t n;
    if (x >  32767.0f) { x =  32767.0f; }
    if (x < -32768.0f) { x = -32768.0f; }
    n = (int32_t)x;
    d[k]      = (uint8_t)((uint32_t)n & 0xFFU);
    d[k + 1U] = (uint8_t)(((uint32_t)n >> 8) & 0xFFU);
}

/* Velocidad y objetos de mensaje. Los pines y el reloj ya los ha dado CPU1 */
void can_proto_init(void)
{
    CAN_initModule(CANA_BASE);
    /* 125 MHz / 25 TQ, SJW = 4, muestreo al 68 %. Con el oscilador interno
     * (sin cuarzo) importa el margen: admite +-0.8 % entre los dos nodos.   */
    CAN_setBitRate(CANA_BASE, CM_CLK_FREQ, CAN_BITRATE, 25U);

    CAN_setupMessageObject(CANA_BASE, OBJ_CMD,  CAN_ID_CMD,  CAN_MSG_FRAME_STD,
                           CAN_MSG_OBJ_TYPE_RX, 0U, CAN_MSG_OBJ_NO_FLAGS, 8U);
    CAN_setupMessageObject(CANA_BASE, OBJ_REF1, CAN_ID_REF1, CAN_MSG_FRAME_STD,
                           CAN_MSG_OBJ_TYPE_RX, 0U, CAN_MSG_OBJ_NO_FLAGS, 8U);
    CAN_setupMessageObject(CANA_BASE, OBJ_REF2, CAN_ID_REF2, CAN_MSG_FRAME_STD,
                           CAN_MSG_OBJ_TYPE_RX, 0U, CAN_MSG_OBJ_NO_FLAGS, 8U);
    CAN_setupMessageObject(CANA_BASE, OBJ_AUX,  CAN_ID_AUX,  CAN_MSG_FRAME_STD,
                           CAN_MSG_OBJ_TYPE_RX, 0U, CAN_MSG_OBJ_NO_FLAGS, 8U);

    CAN_setupMessageObject(CANA_BASE, OBJ_ST,   CAN_ID_ST,   CAN_MSG_FRAME_STD,
                           CAN_MSG_OBJ_TYPE_TX, 0U, CAN_MSG_OBJ_NO_FLAGS, 8U);
    CAN_setupMessageObject(CANA_BASE, OBJ_M1,   CAN_ID_M1,   CAN_MSG_FRAME_STD,
                           CAN_MSG_OBJ_TYPE_TX, 0U, CAN_MSG_OBJ_NO_FLAGS, 8U);
    CAN_setupMessageObject(CANA_BASE, OBJ_M2,   CAN_ID_M2,   CAN_MSG_FRAME_STD,
                           CAN_MSG_OBJ_TYPE_TX, 0U, CAN_MSG_OBJ_NO_FLAGS, 8U);
    CAN_setupMessageObject(CANA_BASE, OBJ_DC,   CAN_ID_DC,   CAN_MSG_FRAME_STD,
                           CAN_MSG_OBJ_TYPE_TX, 0U, CAN_MSG_OBJ_NO_FLAGS, 8U);

    CAN_startModule(CANA_BASE);
}

/* Pasa a CPU1 lo que haya llegado. Cada trama actualiza sólo sus campos */
void can_proto_poll_rx(void)
{
    volatile ipc_cm_c1_t *o = &g_ipc_cm_c1;
    uint8_t d[8];
    uint32_t k;
    uint16_t got = 0U;

    if (CAN_readMessage(CANA_BASE, OBJ_CMD, d))
    {
        o->flags       = (uint32_t)d[0] | ((uint32_t)d[1] << 8);
        o->mode_req[0] = d[2];
        o->mode_req[1] = d[3];
        got = 1U;
    }
    for (k = 0U; k < 2U; k++)
    {
        if (CAN_readMessage(CANA_BASE, (k == 0U) ? OBJ_REF1 : OBJ_REF2, d))
        {
            o->p_ref_pu[k] = (float)rd_i16(d, 0U) * 0.001f;
            o->q_ref_pu[k] = (float)rd_i16(d, 2U) * 0.001f;
            o->id_ref[k]   = (float)rd_i16(d, 4U) * 0.01f;
            o->iq_ref[k]   = (float)rd_i16(d, 6U) * 0.01f;
            got = 1U;
        }
    }
    if (CAN_readMessage(CANA_BASE, OBJ_AUX, d))
    {
        o->vdc_ref   = (float)rd_i16(d, 0U) * 0.1f;
        o->eta_ol    = (float)rd_i16(d, 2U) * 0.001f;
        o->vd_ref[0] = (float)rd_i16(d, 4U) * 0.1f;
        o->vq_ref[0] = (float)rd_i16(d, 6U) * 0.1f;
        o->vd_ref[1] = o->vd_ref[0];
        o->vq_ref[1] = o->vq_ref[0];
        got = 1U;
    }

    if (got != 0U)
    {
        g_can_rx_total++;
        g_can_last_rx_ms = g_cm_ms;
        o->src = CMSRC_CAN;
        o->rx_count++;
        o->seq++;               /* lo último: CPU1 ve la consigna completa */
    }
}

/* El DCAN se queda en reposo (INIT = 1) tras un bus-off: hay que sacarlo por
 * software; entonces espera él solo los 128 x 11 bits recesivos.            */
void can_proto_service(void)
{
    const uint32_t st = CAN_getStatus(CANA_BASE);
    uint32_t rec, tec;

    (void)CAN_getErrorCount(CANA_BASE, &rec, &tec);
    g_can_rec = rec;
    g_can_tec = tec;
    g_ipc_cm_c1.can_status = st;
    if ((st & CAN_STATUS_BUS_OFF) != 0U)
    {
        g_ipc_cm_c1.can_busoff_count++;
        CAN_startModule(CANA_BASE);
    }
}

/* Las cuatro tramas de estado, cada CAN_TX_PERIOD_MS */
void can_proto_send_status(void)
{
    const volatile ipc_c1_cm_t *s = &g_ipc_c1_cm;
    uint8_t d[8];
    uint32_t k;
    float vavg;

    d[0] = (uint8_t)((s->conv_state[0] & 0xFU) | ((s->conv_state[1] & 0xFU) << 4));
    d[1] = (uint8_t)s->conv_fault[0];
    d[2] = (uint8_t)s->conv_fault[1];
    d[3] = (uint8_t)s->din;
    d[4] = (uint8_t)s->conv_not_ready[0];
    d[5] = (uint8_t)s->conv_not_ready[1];
    d[6] = (uint8_t)(s->heartbeat & 0xFFU);
    d[7] = (uint8_t)((s->heartbeat >> 8) & 0xFFU);
    CAN_sendMessage(CANA_BASE, OBJ_ST, 8U, d);

    for (k = 0U; k < 2U; k++)
    {
        vavg = (s->vrms[3U * k] + s->vrms[3U * k + 1U] + s->vrms[3U * k + 2U]) * (1.0f / 3.0f);
        wr_i16(d, 0U, s->p[k] / S_BASE_VA, 1000.0f);
        wr_i16(d, 2U, s->q[k] / S_BASE_VA, 1000.0f);
        wr_i16(d, 4U, s->omega[k] * 0.159154943f, 100.0f);     /* rad/s -> Hz */
        wr_i16(d, 6U, vavg, 10.0f);
        CAN_sendMessage(CANA_BASE, (k == 0U) ? OBJ_M1 : OBJ_M2, 8U, d);
    }

    wr_i16(d, 0U, s->vdc,    10.0f);
    wr_i16(d, 2U, s->vdc2,   10.0f);
    wr_i16(d, 4U, s->idc[0], 100.0f);
    wr_i16(d, 6U, s->idc[1], 100.0f);
    CAN_sendMessage(CANA_BASE, OBJ_DC, 8U, d);
}
