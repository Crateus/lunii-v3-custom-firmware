/* clktest — bascule SYSCLK 16 MHz (HSI, posé par le bootloader) -> 96 MHz
 * (PLL depuis HSE 25 MHz) EN PLEIN XIP QSPI, avec les valeurs LUES sur
 * l'app d'origine, et configure ck48 = PLLSAI-P = 48 MHz pour l'USB.
 *
 * But : prouver que (a) le HSE démarre, (b) le PLL/PLLSAI verrouillent,
 * (c) SYSCLK bascule sur PLL, (d) l'XIP survit à 96 MHz (le compteur de
 * vie SIG(0x90) continue d'incrémenter = le code tourne encore depuis la
 * QSPI à 96 MHz).
 *
 * Signatures @0x2003FF00 (relecture SWD) :
 *   FF00 magic 0x05C10C01
 *   FF04 étape atteinte : 1=HSEON 2=HSERDY 3=PLLRDY 4=PLLSAIRDY 5=SW=PLL ok
 *   FF08 RCC_CR    après switch
 *   FF0C RCC_CFGR  après switch (SWS doit = PLL)
 *   FF10 RCC_PLLCFGR
 *   FF14 RCC_PLLSAICFGR
 *   FF18 RCC_DCKCFGR2 (CK48MSEL bit27)
 *   FF1C RCC_CR juste avant switch (debug)
 *   FF90 compteur de vie (incrémente = XIP vivant à 96 MHz)
 */
#include "stm32f730.h"

#define SIG(off) REG32(0x2003FF00u + (off))

#define RCC_CR_x        REG32(RCC_BASE + 0x00)
#define RCC_PLLCFGR_x   REG32(RCC_BASE + 0x04)
#define RCC_CFGR_x      REG32(RCC_BASE + 0x08)
#define RCC_PLLSAICFGR_x REG32(RCC_BASE + 0x88)
#define RCC_DCKCFGR2_x  REG32(RCC_BASE + 0x90)
#define FLASH_ACR_x     REG32(0x40023C00u)

int main(void)
{
    SIG(0x00) = 0x05C10C01u;

    /* 1) HSE on */
    RCC_CR_x |= (1u << 16);                 /* HSEON */
    SIG(0x04) = 1u;
    while (!(RCC_CR_x & (1u << 17))) { }     /* HSERDY (hang ici si pas de HSE) */
    SIG(0x04) = 2u;

    /* 2) latence flash AVANT de monter l'horloge */
    FLASH_ACR_x = 3u;

    /* 3) PLL principal : M=25, N=192, P=2 (champ 0), Q=4, source HSE */
    RCC_PLLCFGR_x = 25u | (192u << 6) | (0u << 16) | (1u << 22) | (4u << 24);
    RCC_CR_x |= (1u << 24);                 /* PLLON */
    while (!(RCC_CR_x & (1u << 25))) { }     /* PLLRDY */
    SIG(0x04) = 3u;

    /* 4) PLLSAI : N=192, P=4 (champ 1) ; M partagé=25 -> PLLSAI-P = 48 MHz */
    RCC_PLLSAICFGR_x = (192u << 6) | (1u << 16) | (4u << 24);
    RCC_CR_x |= (1u << 28);                 /* PLLSAION */
    while (!(RCC_CR_x & (1u << 29))) { }     /* PLLSAIRDY */
    SIG(0x04) = 4u;

    /* 5) prescalers : HCLK=/1, APB1=/2, APB2=/2 (avant le switch) */
    RCC_CFGR_x = (RCC_CFGR_x & ~((0xFu << 4) | (7u << 10) | (7u << 13)))
               | (4u << 10) | (4u << 13);

    SIG(0x1C) = RCC_CR_x;                    /* debug : CR juste avant switch */

    /* 6) SYSCLK = PLL (le prochain fetch vient de la QSPI à 96 MHz) */
    RCC_CFGR_x = (RCC_CFGR_x & ~3u) | 2u;
    while (((RCC_CFGR_x >> 2) & 3u) != 2u) { }
    SIG(0x04) = 5u;

    /* 7) ck48 = PLLSAI-P */
    RCC_DCKCFGR2_x |= (1u << 27);

    /* instantanés registres après switch */
    SIG(0x08) = RCC_CR_x;
    SIG(0x0C) = RCC_CFGR_x;
    SIG(0x10) = RCC_PLLCFGR_x;
    SIG(0x14) = RCC_PLLSAICFGR_x;
    SIG(0x18) = RCC_DCKCFGR2_x;

    /* compteur de vie : s'il incrémente, l'XIP tourne à 96 MHz */
    for (volatile uint32_t n = 0; ; n++) {
        SIG(0x90) = n;
    }
}
