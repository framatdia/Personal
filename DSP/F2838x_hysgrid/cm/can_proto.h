/*============================================================================
 *  can_proto.h  -  Protocolo CAN del armario (DCAN-A, en el CM)
 *
 *  Tramas estándar de 11 bits y 8 bytes, little-endian. Base del equipo:
 *     CAN_ID_BASE = 0x100 + 0x10 * DEVICE_CAN_NODE(DEVICE)
 *
 *  Recepción (maestro -> armario):
 *   base+0 CMD   u16 flags (CMF_xxx de ipc_shared.h), u8 modo conv1,
 *                u8 modo conv2 (0 = no cambiar; sólo se aplica en parado)
 *   base+1 REF1  i16 P [0.001 pu], i16 Q [0.001 pu], i16 id [0.01 A], i16 iq [0.01 A]
 *   base+2 REF2  igual para el convertidor 2
 *   base+3 AUX   i16 Vdc* [0.1 V], i16 eta_ol [0.001], i16 vd* [0.1 V], i16 vq* [0.1 V]
 *
 *  Transmisión (armario -> maestro), cada CAN_TX_PERIOD_MS:
 *   base+8  ST   u8 estados (conv1 | conv2<<4), u8 fallo1, u8 fallo2, u8 DIN,
 *                u8 no_listo1, u8 no_listo2, u16 latido
 *   base+9  M1   i16 P [0.001 pu], i16 Q [0.001 pu], i16 f [0.01 Hz], i16 Vrms [0.1 V]
 *   base+10 M2   igual para el convertidor 2
 *   base+11 DC   i16 Vdc1 [0.1 V], i16 Vdc2 [0.1 V], i16 Idc1 [0.01 A], i16 Idc2 [0.01 A]
 *
 *  Es un protocolo nuevo (el antiguo era de un solo convertidor). Si hay que
 *  mantener el del maestro actual, sólo cambia este archivo y can_proto.c.
 *===========================================================================*/
#ifndef CAN_PROTO_H
#define CAN_PROTO_H

#include <stdint.h>
#include "app_config.h"

#define CAN_BITRATE         1000000UL   /* como el eCAN del F28335 antiguo  */
#define CAN_TX_PERIOD_MS    100U
#define CAN_ID_BASE         (0x100UL + 0x10UL * DEVICE_CAN_NODE(DEVICE))

#define CAN_ID_CMD          (CAN_ID_BASE + 0x0UL)
#define CAN_ID_REF1         (CAN_ID_BASE + 0x1UL)
#define CAN_ID_REF2         (CAN_ID_BASE + 0x2UL)
#define CAN_ID_AUX          (CAN_ID_BASE + 0x3UL)
#define CAN_ID_ST           (CAN_ID_BASE + 0x8UL)
#define CAN_ID_M1           (CAN_ID_BASE + 0x9UL)
#define CAN_ID_M2           (CAN_ID_BASE + 0xAUL)
#define CAN_ID_DC           (CAN_ID_BASE + 0xBUL)

extern volatile uint32_t g_can_last_rx_ms;   /* g_cm_ms de la última consigna */
extern volatile uint32_t g_can_rx_total;

void can_proto_init(void);
void can_proto_poll_rx(void);
void can_proto_send_status(void);
void can_proto_service(void);        /* estado del bus y recuperación de bus-off */

#endif /* CAN_PROTO_H */
