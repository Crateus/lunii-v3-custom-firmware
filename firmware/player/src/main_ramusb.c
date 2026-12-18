/* Test voie TRANSCEIVER FS de l'OTG_HS (PB14/15 AF12) avec 48 MHz propre
 * (PLLQ depuis HSE 24 MHz), exécuté en RAM. On espère enfin recevoir des SETUP.
 *
 *   0x2003FF00 : magic 0x05710F55
 *   0x2003FF04 : HSE   0x2003FF08 : sysclk src (2=PLL)
 *   0x2003FF0C : dbg_state  (bit0 USBRST, b1 ENUMDNE, b2 SETUP, b5 SET_CONFIG)
 *   0x2003FF10 : configured|DCFG
 *   0x2003FF30.. : usb_debug (RXFLVL, GRXSTSP, OEPINT, DOEPINT, STUP, SETUP, USBRST, IEPINT)
 */
#include "stm32f730.h"
#include "usb.h"

#define SIG(off)  REG32(0x2003FF00u + (off))

extern void clock48(void);
extern uint32_t clock_sysclk_src(void);
extern void ost_system_delay_ms(uint32_t ms);

int main(void)
{
    SIG(0x00) = 0x05710F55u;
    int hse = usb_hse_enable();
    SIG(0x04) = (uint32_t)hse;
    if (!hse) { SIG(0x08) = 0xDEAD0000u; for (;;) { } }
    clock48();                                   /* SYSCLK=PLL 48 MHz, PLLQ=48 MHz */
    SIG(0x08) = clock_sysclk_src();

    for (int k = 0; k < 12; k++) SIG(0x0Cu + (uint32_t)k * 4u) = 0;   /* efface restes */
    for (int k = 0; k < 8; k++)  SIG(0x30u + (uint32_t)k * 4u) = 0;

    usb_reset_diag();
    usb_fs_bringup();                            /* voie transceiver FS + CK48 */

    for (;;) {
        usb_poll();
        uint32_t s[5], dbg[8];
        usb_snapshot(s); usb_debug(dbg);
        SIG(0x0C) = s[3];
        SIG(0x10) = s[4];
        for (int k = 0; k < 8; k++) SIG(0x30 + k * 4) = dbg[k];
        ost_system_delay_ms(1);
    }
}
