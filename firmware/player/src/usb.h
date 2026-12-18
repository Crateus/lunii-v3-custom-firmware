#ifndef USB_H
#define USB_H
#include <stdint.h>
int  usb_hse_enable(void);           /* 1 si HSE prêt, 0 si pas de quartz */
void usb_gpio_clock(void);           /* GPIOB + horloges OTG_HS/ULPI/PHYC */
int  usb_core_connect(uint32_t sel, uint32_t dspd); /* PHY HS interne ; dspd 0=HS 1=FS */
void usb_set_ldo_mode(int set);      /* 1=écrit le bit LDO, 0=le laisse à 0 (test quirk) */
void usb_fs_bringup(void);           /* voie transceiver FS OTG_HS (PB14/15 AF12, CK48) */
void usb_disconnect(void);           /* soft-disconnect (SDIS) */
void usb_reset_diag(void);           /* remet à zéro dbg_state + compteurs */
void usb_poll(void);                 /* à appeler en boucle serrée (pas d'IRQ) */
void usb_snapshot(uint32_t *out5);   /* CID, GINTSTS, DSTS, dbg_state, configured|DCFG */
void usb_debug(uint32_t *out8);      /* compteurs RXFLVL/OEPINT/STUP/USBRST... */
#endif
