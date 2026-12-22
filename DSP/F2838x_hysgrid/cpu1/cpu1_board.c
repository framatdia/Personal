/*============================================================================
 *  cpu1_board.c  -  BSP de CPU1: relojes, reparto de periféricos, pines y
 *                   arranque de CPU2 y CM.
 *
 *  CPU1 es el único núcleo que toca el mux de pines y los registros de
 *  propiedad (CPUSEL, PALLOCATE). Todo lo dependiente de la placa sale de
 *  board_pins.h, que lo elige DEVICE (app_config.h).
 *===========================================================================*/
#include "driverlib.h"
#include "device.h"
#include "board_pins.h"
#include "cpu1.h"

static const uint16_t s_leg_reset[LEG_COUNT]  = PINS_LEG_RESET;
static const uint16_t s_leg_fault[LEG_COUNT]  = PINS_LEG_FAULT;
static const uint16_t s_leg_enable[LEG_COUNT] = PINS_LEG_ENABLE;
static const uint16_t s_led[4]                = PINS_LED;
static const uint16_t s_din[DIG_IN_COUNT]     = PINS_DIG_IN;

static const uint32_t s_pwm_pincfg[16] =
{
    GPIO_0_EPWM1A,  GPIO_1_EPWM1B,  GPIO_2_EPWM2A,  GPIO_3_EPWM2B,
    GPIO_4_EPWM3A,  GPIO_5_EPWM3B,  GPIO_6_EPWM4A,  GPIO_7_EPWM4B,
    GPIO_8_EPWM5A,  GPIO_9_EPWM5B,  GPIO_10_EPWM6A, GPIO_11_EPWM6B,
    GPIO_12_EPWM7A, GPIO_13_EPWM7B, GPIO_14_EPWM8A, GPIO_15_EPWM8B,
};

/*--- Ayudas de pines -------------------------------------------------------*/
static void pin_out(uint16_t pin, uint16_t level)
{
    if (pin == PIN_NONE) { return; }
    GPIO_setPadConfig(pin, GPIO_PIN_TYPE_STD);
    GPIO_writePin(pin, level);
    GPIO_setDirectionMode(pin, GPIO_DIR_MODE_OUT);
    GPIO_setControllerCore(pin, GPIO_CORE_CPU1);
}

/* Entrada con filtro de 6 muestras (~1.2 us). invert: activo a nivel bajo
 * -> se lee 1 = activo (también hacia la Input X-BAR).                      */
static void pin_in(uint16_t pin, uint16_t invert)
{
    if (pin == PIN_NONE) { return; }
    GPIO_setDirectionMode(pin, GPIO_DIR_MODE_IN);
    GPIO_setPadConfig(pin, (invert != 0U) ? (GPIO_PIN_TYPE_PULLUP | GPIO_PIN_TYPE_INVERT)
                                          : GPIO_PIN_TYPE_PULLUP);
    GPIO_setQualificationPeriod(pin, 20U);
    GPIO_setQualificationMode(pin, GPIO_QUAL_6SAMPLE);
    GPIO_setControllerCore(pin, GPIO_CORE_CPU1);
}

static void pins_init(void)
{
    uint16_t k;

    /* PWM: las ePWM arrancan disparadas (salidas a 0) antes de dar el mux */
    for (k = 0U; k < 16U; k++)
    {
        GPIO_setPadConfig(k, GPIO_PIN_TYPE_STD);
        GPIO_setPinConfig(s_pwm_pincfg[k]);
    }

    /* Drivers: enable a 0, reset en reposo, faults activos a nivel bajo */
    for (k = 0U; k < LEG_COUNT; k++)
    {
        pin_out(s_leg_enable[k], 0U);
        pin_out(s_leg_reset[k], 0U);
        pin_in(s_leg_fault[k], 1U);
    }

    for (k = 0U; k < 4U; k++)
    {
        pin_out(s_led[k], 0U);
    }
    for (k = 0U; k < DIG_IN_COUNT; k++)
    {
        pin_in(s_din[k], 1U);       /* entradas activas a nivel bajo (VERIFICAR) */
    }

    pin_out(PIN_WDI, 0U);
    pin_in(PIN_WDO, 0U);

    /* Sincronismo: SYNCO por OUTPUTXBAR1, SYNCI a INPUTXBAR5 (cpu1_protect.c) */
#if (EXT_SYNC_OUT == 1)
    GPIO_setPadConfig(PIN_SYNC_OUT, GPIO_PIN_TYPE_STD);
    GPIO_setPinConfig(GPIO_34_OUTPUTXBAR1);
#endif
    pin_in(PIN_SYNC_IN, 0U);
    GPIO_setQualificationMode(PIN_SYNC_IN, GPIO_QUAL_ASYNC);

    /* CAN-A: pines aquí, el periférico es del CM */
    GPIO_setPinConfig(PINCFG_CAN_RX);
    GPIO_setPinConfig(PINCFG_CAN_TX);
    GPIO_setQualificationMode(PIN_CAN_RX, GPIO_QUAL_ASYNC);

#if (BOARD == BOARD_ARMARIO)
    /* Flash SPI de parámetros: CS por software */
    pin_out(PIN_SPI_FLASH_CS, 1U);
    GPIO_setPinConfig(PINCFG_SPI_SIMO);
    GPIO_setPinConfig(PINCFG_SPI_SOMI);
    GPIO_setPinConfig(PINCFG_SPI_CLK);
    GPIO_setQualificationMode(59U, GPIO_QUAL_ASYNC);

    /* RS-485 en recepción (polaridades a VERIFICAR con el esquemático) */
    GPIO_setPinConfig(PINCFG_SCIB_TX);
    GPIO_setPinConfig(PINCFG_SCIB_RX);
    pin_out(PIN_485B_DEn, 1U);
    pin_out(PIN_485B_RE, 0U);
    pin_out(PIN_485B_HFn, 0U);
    GPIO_setPinConfig(PINCFG_SCIC_TX);
    GPIO_setPinConfig(PINCFG_SCIC_RX);
    pin_out(PIN_485C_DEn, 1U);
    pin_out(PIN_485C_RE, 0U);
    pin_out(PIN_485C_HFn, 0U);
#endif

#if (BOARD_HAS_ETH == 1U)
    /* Ethernet MII (EMAC del CM): PHY KSZ8041 en la placa, DP83822 en la
     * controlCARD del Typhoon                                               */
    SysCtl_setEnetClk(SYSCTL_ENETCLKOUT_DIV_2, SYSCTL_SOURCE_SYSPLL);
    GPIO_setPinConfig(GPIO_105_ENET_MDIO_CLK);
    GPIO_setPinConfig(GPIO_106_ENET_MDIO_DATA);
    GPIO_setPinConfig(GPIO_109_ENET_MII_CRS);
    GPIO_setPinConfig(GPIO_110_ENET_MII_COL);
    GPIO_setPinConfig(GPIO_111_ENET_MII_RX_CLK);
    GPIO_setPinConfig(GPIO_112_ENET_MII_RX_DV);
    GPIO_setPinConfig(GPIO_113_ENET_MII_RX_ERR);
    GPIO_setPinConfig(GPIO_114_ENET_MII_RX_DATA0);
    GPIO_setPinConfig(GPIO_115_ENET_MII_RX_DATA1);
    GPIO_setPinConfig(GPIO_116_ENET_MII_RX_DATA2);
    GPIO_setPinConfig(GPIO_117_ENET_MII_RX_DATA3);
    GPIO_setPinConfig(GPIO_118_ENET_MII_TX_EN);
    GPIO_setPinConfig(PINCFG_ETH_TX_CLK);
    GPIO_setPinConfig(PINCFG_ETH_TXD0);
    GPIO_setPinConfig(GPIO_122_ENET_MII_TX_DATA1);
    GPIO_setPinConfig(GPIO_123_ENET_MII_TX_DATA2);
    GPIO_setPinConfig(GPIO_124_ENET_MII_TX_DATA3);
    pin_in(PIN_ETH_INT, 0U);
    pin_out(PIN_ETH_PWDNn, 1U);
    pin_out(PIN_ETH_RSTn, 0U);      /* reset del PHY: 10 ms a 0 y 50 ms de espera */
    DEVICE_DELAY_US(10000U);
    GPIO_writePin(PIN_ETH_RSTn, 1U);
    DEVICE_DELAY_US(50000U);
#endif
}

void board_init_system(void)
{
    /* Relojes desde el oscilador interno INTOSC2 (ti_support/device.h):
     * SYSCLK 200 MHz, CM 125 MHz por AUXPLL. También flash, copia de
     * .TI.ramfunc y reloj de todos los periféricos.                         */
    Device_init();
    Device_initGPIO();

    /* F28384D: no hay EtherCAT ni CLB. Se apagan también en el F28388D para
     * que el Typhoon pruebe exactamente lo mismo que la placa.               */
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_ECAT);
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_CLB1);
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_CLB2);
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_CLB3);
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_CLB4);
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_CLB5);
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_CLB6);
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_CLB7);
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_CLB8);

    /* ePWM: EPWMCLK = SYSCLK/2 = 100 MHz; relojes parados hasta que las
     * dos CPU hayan configurado sus ePWM (GTBCLKSYNC en main_cpu1.c).       */
    SysCtl_setEPWMClockDivider(SYSCTL_EPWMCLK_DIV_2);
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_GTBCLKSYNC);
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_TBCLKSYNC);

    /* Reparto: ePWM5..8 para CPU2 (conv.2). ADC, CMPSS, X-BAR: CPU1. */
    SysCtl_selectCPUForPeripheralInstance(SYSCTL_CPUSEL_EPWM5, SYSCTL_CPUSEL_CPU2);
    SysCtl_selectCPUForPeripheralInstance(SYSCTL_CPUSEL_EPWM6, SYSCTL_CPUSEL_CPU2);
    SysCtl_selectCPUForPeripheralInstance(SYSCTL_CPUSEL_EPWM7, SYSCTL_CPUSEL_CPU2);
    SysCtl_selectCPUForPeripheralInstance(SYSCTL_CPUSEL_EPWM8, SYSCTL_CPUSEL_CPU2);

    /* CAN-A para el CM. La asignación debe hacerse con el reloj parado
     * (Device_init ya lo había habilitado).                                 */
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_CANA);
    SysCtl_allocateSharedPeripheral(SYSCTL_PALLOCATE_CAN_A, 0x1U);
    SysCtl_enablePeripheral(SYSCTL_PERIPH_CLK_CANA);

    pins_init();

    /* GS8 para el DMA de CPU2 (buffer de ciclos de trabajo) */
    MemCfg_setGSRAMControllerSel(MEMCFG_SECT_GS8, MEMCFG_GSRAMCONTROLLER_CPU2);

    /* Arranque de CPU2 y CM */
#ifdef _FLASH
    Device_bootCPU2(BOOTMODE_BOOT_TO_FLASH_SECTOR0);
    Device_bootCM(BOOTMODE_BOOT_TO_FLASH_SECTOR0);
#else
    Device_bootCPU2(BOOTMODE_BOOT_TO_M0RAM);
    Device_bootCM(BOOTMODE_BOOT_TO_S0RAM);
#endif
}

/*--- Salidas a los drivers ---------------------------------------------------
 * Con 3 hilos la rama de neutro no se habilita. En el Typhoon las 4 ramas
 * de un convertidor comparten pin: manda el estado de las fases.            */
void board_set_leg_enable(uint16_t conv, uint16_t on, uint32_t wires)
{
    uint16_t k;
    const uint16_t first = (uint16_t)(conv * 4U);
    for (k = 0U; k < 4U; k++)
    {
        uint16_t pin = s_leg_enable[first + k];
        uint16_t lvl = on;
        if ((k == 3U) && (wires != 4U) && (pin != s_leg_enable[first]))
        {
            lvl = 0U;
        }
        if (pin != PIN_NONE)
        {
            GPIO_writePin(pin, lvl);
        }
    }
}

void board_pulse_leg_reset(uint16_t conv, uint16_t level)
{
    uint16_t k;
    const uint16_t first = (uint16_t)(conv * 4U);
    for (k = 0U; k < 4U; k++)
    {
        if (s_leg_reset[first + k] != PIN_NONE)
        {
            GPIO_writePin(s_leg_reset[first + k], level);
        }
    }
}

void board_set_led(uint16_t idx, uint16_t on)
{
    if ((idx < 4U) && (s_led[idx] != PIN_NONE))
    {
        GPIO_writePin(s_led[idx], on);
    }
}

uint16_t board_read_din(void)
{
    uint16_t k, v = 0U;
    for (k = 0U; k < DIG_IN_COUNT; k++)
    {
        if ((s_din[k] != PIN_NONE) && (GPIO_readPin(s_din[k]) != 0U))
        {
            v |= (uint16_t)(1U << k);
        }
    }
    return v;
}

uint16_t board_read_driver_faults(void)
{
    uint16_t k, v = 0U;
    for (k = 0U; k < LEG_COUNT; k++)
    {
        if ((s_leg_fault[k] != PIN_NONE) && (GPIO_readPin(s_leg_fault[k]) != 0U))
        {
            v |= (uint16_t)(1U << k);
        }
    }
    return v;
}

void board_kick_watchdog(void)
{
#if (PIN_WDI != PIN_NONE)
    GPIO_togglePin(PIN_WDI);
#endif
}
