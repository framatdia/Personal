/*============================================================================
 *  board_pins.h  -  Pinout por placa (lo elige DEVICE a través de BOARD)
 *
 *  BOARD_ARMARIO: esquemático EsquemasDSP_29_04_2022.pdf, hoja 17.
 *  BOARD_TYPHOON: HIL DSP 180 Interface + TMDSCNCD28388D.
 *     DI1..16  <- GPIO0..15 (PWM, igual que la placa)
 *     DI17..24 <- GPIO34, 39, 40, 41, 125 (44 en otras tarjetas), 45, 48, 49
 *     DO1..4   -> GPIO54..57      DO5..8  -> GPIO50..53
 *     DO9..12  -> GPIO35..38      DO13..16-> GPIO60..63
 *     AO1..24  -> los mismos 24 pines ADC que usa la placa (el HIL101 sólo
 *                 tiene AO1..16, ver g_conv_ch_map en calib.c)
 *  En el modelo de Typhoon hay que replicar la lógica de la placa: faults
 *  activos a nivel bajo y enables activos a nivel alto.
 *
 *  Sólo lo usa CPU1 (es quien configura el mux de pines).
 *===========================================================================*/
#ifndef BOARD_PINS_H
#define BOARD_PINS_H

#include "app_config.h"
#include "driverlib.h"

#define PIN_NONE    0xFFFFU

/* Rama k (0..7): ePWM(k+1), GPIO 2k (A) y 2k+1 (B), igual en las dos placas */
#define LEG_COUNT   8U

#if (BOARD == BOARD_ARMARIO)
/*----------------------------------------------------------------------------*/
#define PINS_LEG_RESET      { 16U, 18U, 20U, 22U, 24U, 26U, 28U, 30U }
#define PINS_LEG_FAULT      { 17U, 19U, 21U, 23U, 25U, 27U, 29U, 31U }
#define PINS_LEG_ENABLE     { 156U, 157U, 158U, 159U, 160U, 161U, 162U, 163U }
#define PINS_LED            { 168U, 167U, 166U, 165U }   /* LED_1..LED_4    */
#define PINS_DIG_IN         { 141U, 142U, 143U, 144U, 145U, 146U, 147U, 148U }
#define DIG_IN_COUNT        8U

#define PIN_SYNC_OUT        34U
#define PIN_SYNC_IN         35U
#define PIN_WDI             83U     /* watchdog externo: pulso periódico     */
#define PIN_WDO             82U

#define PIN_CAN_RX          36U
#define PIN_CAN_TX          37U
#define PINCFG_CAN_RX       GPIO_36_CANA_RX
#define PINCFG_CAN_TX       GPIO_37_CANA_TX

/* Flash de parámetros SST25VF040B en SPIA (STE como GPIO) */
#define PIN_SPI_FLASH_CS    57U
#define PINCFG_SPI_SIMO     GPIO_58_SPIA_SIMO
#define PINCFG_SPI_SOMI     GPIO_59_SPIA_SOMI
#define PINCFG_SPI_CLK      GPIO_60_SPIA_CLK

/* RS-485 */
#define PINCFG_SCIB_TX      GPIO_54_SCIB_TX
#define PINCFG_SCIB_RX      GPIO_55_SCIB_RX
#define PIN_485B_DEn        51U
#define PIN_485B_RE         52U
#define PIN_485B_HFn        53U
#define PINCFG_SCIC_TX      GPIO_38_SCIC_TX
#define PINCFG_SCIC_RX      GPIO_39_SCIC_RX
#define PIN_485C_HFn        40U
#define PIN_485C_RE         41U
#define PIN_485C_DEn        136U

#define BOARD_HAS_ETH       1U      /* KSZ8041 en MII, GPIO105..124          */
#define PIN_ETH_RSTn        119U
#define PIN_ETH_INT         108U
#define PIN_ETH_PWDNn       PIN_NONE
#define PINCFG_ETH_TX_CLK   GPIO_120_ENET_MII_TX_CLK
#define PINCFG_ETH_TXD0     GPIO_121_ENET_MII_TX_DATA0

#elif (BOARD == BOARD_TYPHOON)
/*----------------------------------------------------------------------------*/
#define PINS_LEG_RESET      { PIN_NONE, PIN_NONE, PIN_NONE, PIN_NONE,          \
                              PIN_NONE, PIN_NONE, PIN_NONE, PIN_NONE }
/* Faults: conv.1 <- DO5..8, conv.2 <- DO13..16 */
#define PINS_LEG_FAULT      { 50U, 51U, 52U, 53U, 60U, 61U, 62U, 63U }
/* Un enable por convertidor: conv.1 -> DI19 (GPIO40), conv.2 -> DI20 (GPIO41) */
#define PINS_LEG_ENABLE     { 40U, 40U, 40U, 40U, 41U, 41U, 41U, 41U }
/* LED_1..4 -> DI21..24 (se ven en el SCADA del HIL). En la TMDSCNCD28388D el
 * pin HSEC 90 (DI21) no es GPIO44, sino GPIO125: GPIO44 es el TX_CLK del PHY. */
#define PINS_LED            { 125U, 45U, 48U, 49U }
/* Entradas digitales <- DO1..4 */
#define PINS_DIG_IN         { 54U, 55U, 56U, 57U, PIN_NONE, PIN_NONE, PIN_NONE, PIN_NONE }
#define DIG_IN_COUNT        8U

#define PIN_SYNC_OUT        34U     /* DI17 */
#define PIN_SYNC_IN         35U     /* DO9  */
#define PIN_WDI             PIN_NONE
#define PIN_WDO             PIN_NONE

/* CAN-A de la HIL DSP 180 (transceptor SN65HVD232) */
#define PIN_CAN_RX          30U
#define PIN_CAN_TX          31U
#define PINCFG_CAN_RX       GPIO_30_CANA_RX
#define PINCFG_CAN_TX       GPIO_31_CANA_TX

#define PIN_SPI_FLASH_CS    PIN_NONE
/* Ethernet: PHY DP83822 de la controlCARD en MII. Respecto a la placa sólo
 * cambian TX_CLK (GPIO44) y TXD0 (GPIO75), y PWDN/INT (GPIO108) va a 1.      */
#define BOARD_HAS_ETH       1U
#define PIN_ETH_RSTn        119U
#define PIN_ETH_INT         PIN_NONE
#define PIN_ETH_PWDNn       108U
#define PINCFG_ETH_TX_CLK   GPIO_44_ENET_MII_TX_CLK
#define PINCFG_ETH_TXD0     GPIO_75_ENET_MII_TX_DATA0

#else
#error "BOARD no definido"
#endif

/* Entradas digitales con significado (índice en PINS_DIG_IN). Ajustar al
 * cableado del armario. -1 = no se usa.                                     */
#define DIN_EMERGENCY_STOP  0      /* seta: además va a TRIP7 por INPUTXBAR10 */
#define DIN_DOOR_OPEN       (-1)

#endif /* BOARD_PINS_H */
