/*============================================================================
 *  Enlazado en flash para cpu1 (F2838x). Basado en 2838x_FLASH_lnk_cpu1.cmd
 *  de C2000Ware 6.0.1 con estos cambios:
 *   - RAMLS0..3 unidos (8 Kpalabras) para .TI.ramfunc (ISR + ctrl_lib).
 *   - RAMLS4..7 unidos (8 Kpalabras) para .bss/.data.
 *   - Fuera las secciones de los ejemplos de SDFM.
 *===========================================================================*/
MEMORY
{
   BEGIN            : origin = 0x080000, length = 0x000002
   BOOT_RSVD        : origin = 0x000002, length = 0x0001AF
   RAMM0            : origin = 0x0001B1, length = 0x00024F
   RAMM1            : origin = 0x000400, length = 0x0003F8
   RAMD0            : origin = 0x00C000, length = 0x000800
   RAMD1            : origin = 0x00C800, length = 0x000800
   RAMLS03          : origin = 0x008000, length = 0x002000
   RAMLS47          : origin = 0x00A000, length = 0x002000
   RAMGS0           : origin = 0x00D000, length = 0x001000   /* DMA de CPU1 */
   RAMGS1_4         : origin = 0x00E000, length = 0x004000   /* registrador */

   FLASH0           : origin = 0x080002, length = 0x001FFE
   FLASH1           : origin = 0x082000, length = 0x002000
   FLASH2           : origin = 0x084000, length = 0x002000
   FLASH3           : origin = 0x086000, length = 0x002000
   FLASH4           : origin = 0x088000, length = 0x008000
   FLASH5           : origin = 0x090000, length = 0x008000
   FLASH6           : origin = 0x098000, length = 0x008000
   FLASH7           : origin = 0x0A0000, length = 0x008000
   FLASH8           : origin = 0x0A8000, length = 0x008000
   FLASH9           : origin = 0x0B0000, length = 0x008000
   FLASH10          : origin = 0x0B8000, length = 0x002000
   FLASH11          : origin = 0x0BA000, length = 0x002000
   FLASH12          : origin = 0x0BC000, length = 0x002000
   FLASH13          : origin = 0x0BE000, length = 0x001FF0

   /* Cada MSGRAM se parte en dos: la mitad baja para la driverlib (IPC) y
    * la alta, a dirección fija, para las estructuras de ipc_shared.h. Así
    * los dos lados de cada MSGRAM ven las estructuras en el mismo offset.
    * CPU 0x039400 (palabras) = CM 0x20080800 (bytes); CPU 0x038400 = CM 0x20082800 */
   CPU1TOCPU2RAM    : origin = 0x03A000, length = 0x000400
   CPU1TOCPU2_APP   : origin = 0x03A400, length = 0x000400
   CPU2TOCPU1RAM    : origin = 0x03B000, length = 0x000400
   CPU2TOCPU1_APP   : origin = 0x03B400, length = 0x000400
   CPUTOCMRAM       : origin = 0x039000, length = 0x000400
   CPUTOCM_APP      : origin = 0x039400, length = 0x000400
   CMTOCPURAM       : origin = 0x038000, length = 0x000400
   CMTOCPU_APP      : origin = 0x038400, length = 0x000400

   RESET            : origin = 0x3FFFC0, length = 0x000002
}

SECTIONS
{
   codestart        : > BEGIN, ALIGN(8)
   .text            : >> FLASH4 | FLASH5 | FLASH6, ALIGN(8)
   .cinit           : > FLASH1, ALIGN(8)
   .switch          : > FLASH1, ALIGN(8)
   .reset           : > RESET, TYPE = DSECT
   .stack           : > RAMM1
   .init_array      : > FLASH1, ALIGN(8)
   .bss             : >> RAMLS47 | RAMD0
   .bss:output      : > RAMLS47
   .bss:cio         : > RAMLS47
   .data            : >> RAMLS47 | RAMD1
   .sysmem          : > RAMD1
   .const           : >> FLASH7 | FLASH8, ALIGN(8)

   DMA_ADC          : > RAMGS0
   DMA_DUTY         : > RAMGS0
   DBG_LOG          : > RAMGS1_4, type=NOINIT

   MSGRAM_CPU1_TO_CPU2 : > CPU1TOCPU2RAM, type=NOINIT
   MSGRAM_CPU2_TO_CPU1 : > CPU2TOCPU1RAM, type=NOINIT
   MSGRAM_CPU_TO_CM    : > CPUTOCMRAM,    type=NOINIT
   MSGRAM_CM_TO_CPU    : > CMTOCPURAM,    type=NOINIT

   MSGRAM_APP_C1_C2    : > CPU1TOCPU2_APP, type=NOINIT
   MSGRAM_APP_C2_C1    : > CPU2TOCPU1_APP, type=NOINIT
   MSGRAM_APP_C1_CM    : > CPUTOCM_APP,    type=NOINIT
   MSGRAM_APP_CM_C1    : > CMTOCPU_APP,    type=NOINIT

   .TI.ramfunc : {} LOAD = FLASH2 | FLASH3,
                    RUN = RAMLS03,
                    LOAD_START(RamfuncsLoadStart),
                    LOAD_SIZE(RamfuncsLoadSize),
                    LOAD_END(RamfuncsLoadEnd),
                    RUN_START(RamfuncsRunStart),
                    RUN_SIZE(RamfuncsRunSize),
                    RUN_END(RamfuncsRunEnd),
                    ALIGN(8)
}
