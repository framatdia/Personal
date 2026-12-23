/*============================================================================
 *  eth_comm.c  -  Ethernet del armario por UDP (ver eth_comm.h)
 *
 *  lwIP 2.1.2 sin sistema operativo (NO_SYS), con el driver y el puerto de TI
 *  para el F2838x (C2000Ware, libraries/communications/Ethernet). Las ISR de
 *  la EMAC sólo levantan una marca: lwIP se ejecuta entero en el bucle
 *  principal, así que no hay accesos concurrentes a la pila.
 *===========================================================================*/
#include <string.h>
#include "driverlib_cm.h"
#include "cm.h"
#include "inc/hw_emac.h"
#include "utils/lwiplib.h"
#include "driver/ethernet.h"
#include "lwip/udp.h"
#include "lwip/timeouts.h"
#include "ipc_shared.h"
#include "can_proto.h"
#include "eth_comm.h"

extern volatile ipc_cm_c1_t g_ipc_cm_c1;
extern volatile ipc_c1_cm_t g_ipc_c1_cm;
extern volatile uint32_t    g_cm_ms;
extern Ethernet_Device      Ethernet_device_struct;
extern Ethernet_Handle      emac_handle;

volatile uint32_t g_eth_phy_id, g_eth_phy_addr, g_eth_link, g_eth_speed100, g_eth_fdx;
volatile uint32_t g_eth_rx, g_eth_tx, g_eth_tx_err, g_eth_bad, g_eth_ignored;

static volatile uint32_t s_rx_flag, s_tx_flag;
static struct udp_pcb   *s_pcb;
static uint32_t          s_next_tx;

/* MAC administrada localmente: 02:48:59:47:00:<DEVICE> */
static const uint8_t s_mac[6] = { 0x02U, 0x48U, 0x59U, 0x47U, 0x00U, (uint8_t)DEVICE };

/* Registros del PHY (IEEE 802.3, comunes al KSZ8041 y al DP83822) */
#define PHY_BMCR        0U
#define PHY_BMSR        1U
#define PHY_ID1         2U
#define PHY_ID2         3U
#define PHY_ANAR        4U
#define PHY_ANLPAR      5U
#define BMSR_LINK       0x0004U
#define BMSR_AN_DONE    0x0020U
#define AN_100FD        0x0100U
#define AN_100HD        0x0080U
#define AN_10FD         0x0040U

/*--- Enganches de lwiplib y del driver ---------------------------------------*/
void lwIPHostTimerHandler(void) { }

static Ethernet_Pkt_Desc *cb_get_packet(void)
{
    return lwIP_getFreePacket();
}
static Ethernet_Pkt_Desc *cb_rx_packet(Ethernet_Handle h, Ethernet_Pkt_Desc *p)
{
    (void)h;
    return lwIPEthernetIntHandler(p);
}
static void cb_tx_done(Ethernet_Handle h, Ethernet_Pkt_Desc *p)
{
    (void)h;
    (void)lwIPEthernetIntHandler(p);
}

static void isr_emac_tx(void)
{
    Ethernet_clearDMAChannelInterrupt(EMAC_BASE, ETHERNET_DMA_CHANNEL_NUM_0,
                                      ETHERNET_DMA_CH0_STATUS_TI);
    s_tx_flag = 1U;
}
static void isr_emac_rx(void)
{
    Ethernet_clearDMAChannelInterrupt(EMAC_BASE, ETHERNET_DMA_CHANNEL_NUM_0,
                                      ETHERNET_DMA_CH0_STATUS_RI);
    s_rx_flag = 1U;
}

static void plat_int_disable(uint32_t n)        { Interrupt_disable(n); }
static void plat_int_enable(uint32_t n)         { Interrupt_enable(n); }
static void plat_per_enable(uint32_t n)         { SysCtl_enablePeripheral((SysCtl_PeripheralPCLOCKCR)n); }
static void plat_per_reset(uint32_t n)          { SysCtl_resetPeripheral((SysCtl_PeripheralSOFTPRES)n); }

/*--- EMAC ---------------------------------------------------------------------*/
static void emac_init(void)
{
    Ethernet_InitInterfaceConfig ic;
    Ethernet_InitConfig *cfg;
    uint32_t lo = 0U, hi = 0U;

    memset(&ic, 0, sizeof(ic));
    ic.ssbase    = EMAC_SS_BASE;
    ic.enet_base = EMAC_BASE;
    ic.phyMode   = ETHERNET_SS_PHY_INTF_SEL_MII;
    ic.ptrPlatformInterruptDisable = &plat_int_disable;
    ic.ptrPlatformInterruptEnable  = &plat_int_enable;
    ic.ptrPlatformPeripheralEnable = &plat_per_enable;
    ic.ptrPlatformPeripheralReset  = &plat_per_reset;
    ic.peripheralNum   = SYSCTL_PERIPH_CLK_ENET;
    ic.interruptNum[0] = INT_EMAC;
    ic.interruptNum[1] = INT_EMAC_TX0;
    ic.interruptNum[2] = INT_EMAC_TX1;
    ic.interruptNum[3] = INT_EMAC_RX0;
    ic.interruptNum[4] = INT_EMAC_RX1;

    cfg = Ethernet_initInterface(ic);
    (void)Ethernet_getInitConfig(cfg);
    cfg->dmaMode.InterruptMode = ETHERNET_DMA_MODE_INTM_MODE2;
    cfg->pfcbRxPacket   = &cb_rx_packet;
    cfg->pfcbGetPacket  = &cb_get_packet;
    cfg->pfcbFreePacket = &cb_tx_done;
    cfg->numChannels    = 1U;
    (void)Ethernet_getHandle((Ethernet_Handle)1, cfg, &emac_handle);

    Ethernet_disableDmaInterrupt(EMAC_BASE, 0U, (ETHERNET_DMA_CH0_INTERRUPT_ENABLE_TBUE |
                                                 ETHERNET_DMA_CH0_INTERRUPT_ENABLE_NIE));
    Ethernet_enableMTLInterrupt(EMAC_BASE, 0U, ETHERNET_MTL_Q0_INTERRUPT_CONTROL_STATUS_RXOIE);
    HWREG(EMAC_BASE + ETHERNET_O_MMC_RX_INTERRUPT_MASK)     = 0xFFFFFFFFU;
    HWREG(EMAC_BASE + ETHERNET_O_MMC_IPC_RX_INTERRUPT_MASK) = 0xFFFFFFFFU;
    HWREG(EMAC_BASE + ETHERNET_O_MMC_TX_INTERRUPT_MASK)     = 0xFFFFFFFFU;

    Interrupt_registerHandler(INT_EMAC_TX0, &isr_emac_tx);
    Interrupt_registerHandler(INT_EMAC_RX0, &isr_emac_rx);
    Interrupt_registerHandler(INT_EMAC,     &Ethernet_genericISRCustom);

    memcpy(&lo, &s_mac[0], 4U);
    memcpy(&hi, &s_mac[4], 2U);
    Ethernet_setMACAddr(EMAC_BASE, 0U, hi, lo, ETHERNET_CHANNEL_0);
    Ethernet_clearMACConfigurationCustom(EMAC_BASE, ETHERNET_MAC_CONFIGURATION_RE);
    Ethernet_setMACConfigurationCustom(EMAC_BASE, ETHERNET_MAC_CONFIGURATION_RE);
}

/* Busca el PHY en el MDIO (la dirección depende de la placa) */
static void phy_find(void)
{
    uint32_t a, id;
    for (a = 0U; a < 32U; a++)
    {
        Ethernet_configurePHYAddress(EMAC_BASE, (uint8_t)a);
        id = ((uint32_t)Ethernet_readPHYRegister(EMAC_BASE, PHY_ID1) << 16) |
             Ethernet_readPHYRegister(EMAC_BASE, PHY_ID2);
        if ((id != 0U) && (id != 0xFFFFFFFFU))
        {
            g_eth_phy_id   = id;
            g_eth_phy_addr = a;
            return;
        }
    }
    g_eth_phy_addr = 0xFFU;
    Ethernet_configurePHYAddress(EMAC_BASE, 0U);
}

/* Estado del enlace: ajusta la MAC a la velocidad y dúplex negociados */
static void phy_service(void)
{
    uint32_t bmsr, an, link;

    if (g_eth_phy_addr > 31U)
    {
        phy_find();
        return;
    }
    (void)Ethernet_readPHYRegister(EMAC_BASE, PHY_BMSR);    /* bit de enlace retenido */
    bmsr = Ethernet_readPHYRegister(EMAC_BASE, PHY_BMSR);
    link = (uint32_t)(((bmsr & BMSR_LINK) != 0U) && ((bmsr & BMSR_AN_DONE) != 0U));

    if ((link != 0U) && (g_eth_link == 0U))
    {
        an = (uint32_t)Ethernet_readPHYRegister(EMAC_BASE, PHY_ANAR) &
             (uint32_t)Ethernet_readPHYRegister(EMAC_BASE, PHY_ANLPAR);
        g_eth_speed100 = (uint32_t)((an & (AN_100FD | AN_100HD)) != 0U);
        g_eth_fdx = (g_eth_speed100 != 0U) ? (uint32_t)((an & AN_100FD) != 0U)
                                           : (uint32_t)((an & AN_10FD) != 0U);
        if (g_eth_speed100 != 0U)
        {
            Ethernet_setMACConfigurationCustom(EMAC_BASE, ETHERNET_MAC_CONFIGURATION_FES);
        }
        else
        {
            Ethernet_clearMACConfigurationCustom(EMAC_BASE, ETHERNET_MAC_CONFIGURATION_FES);
        }
        if (g_eth_fdx != 0U)
        {
            Ethernet_setMACConfigurationCustom(EMAC_BASE, ETHERNET_MAC_CONFIGURATION_DM);
        }
        else
        {
            Ethernet_clearMACConfigurationCustom(EMAC_BASE, ETHERNET_MAC_CONFIGURATION_DM);
        }
    }
    g_eth_link = link;
    g_ipc_cm_c1.eth_link = link;
}

/*--- UDP ----------------------------------------------------------------------*/
/* Orden recibida por UDP. Sólo se acepta con el tamaño y el magic correctos, y si
 * el CAN no está mandando                                                   */
static void udp_rx(void *arg, struct udp_pcb *pcb, struct pbuf *p,
                   const ip_addr_t *addr, u16_t port)
{
    volatile ipc_cm_c1_t *o = &g_ipc_cm_c1;
    eth_cmd_t c;
    uint32_t k;

    (void)arg;  (void)pcb;  (void)addr;  (void)port;

    if ((p->tot_len != sizeof(c)) || (pbuf_copy_partial(p, &c, sizeof(c), 0U) != sizeof(c)) ||
        (c.magic != ETH_MAGIC_CMD))
    {
        g_eth_bad++;
        o->rx_errors = g_eth_bad;
        pbuf_free(p);
        return;
    }
    pbuf_free(p);
    g_eth_rx++;

    if ((g_can_rx_total != 0U) && ((g_cm_ms - g_can_last_rx_ms) < ETH_CAN_PRIORITY_MS))
    {
        g_eth_ignored++;
        o->eth_rx_ignored = g_eth_ignored;
        return;
    }

    o->flags = c.flags;
    for (k = 0U; k < 2U; k++)
    {
        o->mode_req[k] = c.mode[k];
        o->p_ref_pu[k] = c.p[k];
        o->q_ref_pu[k] = c.q[k];
        o->id_ref[k]   = c.id[k];
        o->iq_ref[k]   = c.iq[k];
        o->vd_ref[k]   = c.vd_ref;
        o->vq_ref[k]   = c.vq_ref;
    }
    o->vdc_ref = c.vdc_ref;
    o->eta_ol  = c.eta_ol;
    o->src     = CMSRC_ETH;
    o->eth_rx_count++;
    o->seq++;                   /* lo último: CPU1 ve la consigna completa */
}

/* Paquete de estado, cada ETH_TX_PERIOD_MS, a ETH_REMOTE_IP */
static void send_status(void)
{
    const volatile ipc_c1_cm_t *s = &g_ipc_c1_cm;
    eth_status_t t;
    struct pbuf *p;
    ip_addr_t dst;
    uint32_t k;

    t.magic     = ETH_MAGIC_STATUS;
    t.count     = g_eth_tx;
    t.heartbeat = s->heartbeat;
    t.cmd_seq   = s->cm_seq_seen;
    t.src       = g_ipc_cm_c1.src;
    t.din       = s->din;
    for (k = 0U; k < 2U; k++)
    {
        t.state[k]     = s->conv_state[k];
        t.fault[k]     = s->conv_fault[k];
        t.not_ready[k] = s->conv_not_ready[k];
        t.mode[k]      = s->conv_mode[k];
        t.p[k]         = s->p[k];
        t.q[k]         = s->q[k];
        t.freq[k]      = s->omega[k] * 0.159154943f;
    }
    for (k = 0U; k < 6U; k++)
    {
        t.vrms[k] = s->vrms[k];
        t.irms[k] = s->irms[k];
    }
    t.vdc = s->vdc;
    t.idc = s->idc[1];

    p = pbuf_alloc(PBUF_TRANSPORT, sizeof(t), PBUF_RAM);
    if (p == NULL)
    {
        g_eth_tx_err++;
        return;
    }
    (void)pbuf_take(p, &t, sizeof(t));
    dst.addr = lwip_htonl(ETH_REMOTE_IP);
    if (udp_sendto(s_pcb, p, &dst, ETH_PORT_STATUS) == ERR_OK) { g_eth_tx++; }
    else                                                       { g_eth_tx_err++; }
    pbuf_free(p);
}

/*--- Interfaz -----------------------------------------------------------------*/
/* IP fija de app_config.h, PHY y puerto de escucha */
void eth_comm_init(void)
{
    g_eth_phy_addr = 0xFFU;

    lwIPInit(CM_CLK_FREQ, s_mac, ETH_LOCAL_IP, ETH_NETMASK, ETH_GATEWAY, IPADDR_USE_STATIC);
    emac_init();
    phy_find();
    lwIPStart(NULL);

    s_pcb = udp_new();
    (void)udp_bind(s_pcb, IP_ADDR_ANY, ETH_PORT_CMD);
    udp_recv(s_pcb, &udp_rx, NULL);

    Interrupt_enable(INT_EMAC_TX0);
    Interrupt_enable(INT_EMAC_RX0);
    Interrupt_enable(INT_EMAC);
    (void)Interrupt_enableInProcessor();
}

/* Vacía las colas de la EMAC. En cada vuelta del bucle principal */
void eth_comm_poll(void)
{
    if (s_rx_flag != 0U)
    {
        s_rx_flag = 0U;         /* antes de vaciar: si llega otra, se repite */
        Ethernet_removePacketsFromRxQueueCustom(
            (Ethernet_DescCh *)&Ethernet_device_struct.dmaObj.rxDma[ETHERNET_DMA_CHANNEL_NUM_0],
            ETHERNET_COMPLETION_NORMAL);
    }
    if (s_tx_flag != 0U)
    {
        s_tx_flag = 0U;
        Ethernet_removePacketsFromTxQueueCustom(
            (Ethernet_DescCh *)&Ethernet_device_struct.dmaObj.txDma[ETHERNET_DMA_CHANNEL_NUM_0],
            ETHERNET_COMPLETION_NORMAL);
    }
}

/* Temporizadores de lwIP, vigilancia del enlace (100 ms) y envío del estado */
void eth_comm_tick_1ms(uint32_t ms)
{
    lwIPTimer(1U);
    sys_check_timeouts();
    if ((ms % 100U) == 0U)
    {
        phy_service();
    }
    if ((g_eth_link != 0U) && (ms >= s_next_tx))
    {
        s_next_tx = ms + ETH_TX_PERIOD_MS;
        send_status();
    }
}
