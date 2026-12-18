/* usbtest — énumération OTG_HS (PHY FS embarqué) AVEC l'horloge correcte.
 * Le vrai blocage historique ("1 USBRST, 0 data") venait d'un 48 MHz imprécis.
 * Ici : switch d'horloge 16->96 MHz validé (clktest) qui fournit un ck48 PRÉCIS
 * (PLLQ=48 MHz depuis HSE 25 MHz), puis usb_fs_bringup() + boucle usb_poll().
 *
 * ost_system_delay_ms est redéfini ici (SysTick @96 MHz) car usb.c l'utilise
 * pour ses temporisations de reset/connect (sinon 6x trop court après switch).
 *
 * Signatures @0x2003FF00 (relecture SWD) :
 *   FF00 magic 0x05B5B001
 *   FF04 étape horloge (5 = SW=PLL ok)
 *   FF08 RCC_CFGR (SWS doit = PLL=2)
 *   -- snapshot (usb_snapshot) --
 *   FF10 CID   FF14 GINTSTS  FF18 DSTS  FF1C dbg_state  FF20 configured|DCFG
 *   -- debug (usb_debug) --
 *   FF30 nb_RXFLVL  FF34 last_GRXSTSP  FF38 nb_OEPINT  FF3C last_DOEPINT
 *   FF40 nb_STUP    FF44 last_SETUP    FF48 nb_USBRST   FF4C nb_IEPINT
 *   FF90 compteur de vie
 */
#include "stm32f730.h"
#include "sdmmc2.h"

#define SIG(off) REG32(0x2003FF00u + (off))

#define RCC_CR_x         REG32(RCC_BASE + 0x00)
#define RCC_PLLCFGR_x    REG32(RCC_BASE + 0x04)
#define RCC_CFGR_x       REG32(RCC_BASE + 0x08)
#define RCC_PLLSAICFGR_x REG32(RCC_BASE + 0x88)
#define RCC_DCKCFGR2_x   REG32(RCC_BASE + 0x90)
#define FLASH_ACR_x      REG32(0x40023C00u)

#define STK_CSR   REG32(0xE000E010)
#define STK_RVR   REG32(0xE000E014)
#define STK_CVR   REG32(0xE000E018)

extern int  usb_hse_enable(void);
extern void usb_gpio_clock(void);
extern int  usb_core_connect(uint32_t sel, uint32_t dspd);
extern void usb_poll(void);
extern void usb_snapshot(uint32_t *out5);
extern void usb_debug(uint32_t *out8);
extern void usb_log(uint32_t *out10);
extern void usb_msc_debug(uint32_t *out5);

static uint32_t g_hclk = 16000000u;

/* delay ms basé sur SysTick (horloge CPU courante) — utilisé AUSSI par usb.c */
void ost_system_delay_ms(uint32_t ms)
{
    STK_RVR = (g_hclk / 1000u) - 1u;
    STK_CVR = 0;
    STK_CSR = 5u;                                /* enable + clksource=HCLK */
    while (ms--) {
        while (!(STK_CSR & (1u << 16))) { }      /* COUNTFLAG */
    }
    STK_CSR = 0;
}

static void clock_96mhz(void)
{
    RCC_CR_x |= (1u << 16);                      /* HSEON */
    SIG(0x04) = 1u;
    while (!(RCC_CR_x & (1u << 17))) { }          /* HSERDY */
    FLASH_ACR_x = 3u;
    RCC_PLLCFGR_x = 25u | (192u << 6) | (0u << 16) | (1u << 22) | (4u << 24);
    RCC_CR_x |= (1u << 24);                       /* PLLON */
    while (!(RCC_CR_x & (1u << 25))) { }
    RCC_PLLSAICFGR_x = (192u << 6) | (1u << 16) | (4u << 24);
    RCC_CR_x |= (1u << 28);                       /* PLLSAION */
    while (!(RCC_CR_x & (1u << 29))) { }
    RCC_CFGR_x = (RCC_CFGR_x & ~((0xFu << 4) | (7u << 10) | (7u << 13)))
               | (4u << 10) | (4u << 13);
    RCC_CFGR_x = (RCC_CFGR_x & ~3u) | 2u;         /* SW = PLL */
    while (((RCC_CFGR_x >> 2) & 3u) != 2u) { }
    RCC_DCKCFGR2_x |= (1u << 27);                 /* ck48 = PLLSAI-P (48 MHz) */
    g_hclk = 96000000u;
    SIG(0x04) = 5u;
    SIG(0x08) = RCC_CFGR_x;
}

int main(void)
{
    SIG(0x00) = 0x05B5B001u;
    clock_96mhz();

    /* carte SD (CLKDIV recalculé pour 96 MHz via -DSD_CORE_HZ) */
    SIG(0x78) = (uint32_t)sd_init();
    SIG(0x7C) = sd_block_count();

    /* Voie PHY HS INTERNE (USBPHYC) — recette live de l'app d'origine :
       HSE 25 MHz -> sel=5 ; DSPD=0 (HIGH SPEED). */
    usb_gpio_clock();                 /* OTGHSEN + ULPIEN + OTGPHYCEN */
    usb_hse_enable();                 /* HSE déjà prêt (96 MHz) */
    int ldo = usb_core_connect(5u, 0u);
    SIG(0x0C) = (uint32_t)ldo;        /* LDO ready ? */

    uint32_t snap[5], dbg[8], lg[10], msc[5];
    for (uint32_t n = 0; ; n++) {
        usb_poll();
        if ((n & 0x3FFu) == 0) {               /* maj périodique des SIG */
            usb_snapshot(snap);
            usb_debug(dbg);
            usb_log(lg);
            usb_msc_debug(msc);
            for (int i = 0; i < 5; i++)  SIG(0x10 + i * 4) = snap[i];
            for (int i = 0; i < 8; i++)  SIG(0x30 + i * 4) = dbg[i];
            for (int i = 0; i < 10; i++) SIG(0x50 + i * 4) = lg[i];
            SIG(0x80) = msc[0];               /* n_cbw */
            SIG(0x84) = msc[1];               /* dernier opcode */
            SIG(0x88) = msc[2];               /* n blocs lus */
            SIG(0x8C) = msc[3];               /* erreur SD */
            SIG(0x90) = n;
        }
    }
}
