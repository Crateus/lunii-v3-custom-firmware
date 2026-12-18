/* Horloge + delay minimalistes pour le test USB en RAM.
 * SYSCLK passe sur le PLL (HSE 24 MHz -> 48 MHz) : HCLK 48 MHz > 30 MHz requis
 * pour l'USB High-Speed. Comme on tourne en RAM (pas d'XIP QSPI), on peut
 * changer l'horloge librement. */
#include "stm32f730.h"

#define RCC_CR_x       REG32(0x40023800)
#define RCC_PLLCFGR_x  REG32(0x40023804)
#define RCC_CFGR_x     REG32(0x40023808)

#define STK_CSR   REG32(0xE000E010)
#define STK_RVR   REG32(0xE000E014)
#define STK_CVR   REG32(0xE000E018)

static uint32_t g_hclk = 16000000u;

/* HSE doit déjà être prêt (usb_hse_enable). Monte SYSCLK à 48 MHz via le PLL. */
void clock48(void)
{
    RCC_CFGR_x = (RCC_CFGR_x & ~3u);             /* SW = HSI d'abord (ré-entrant) */
    while (((RCC_CFGR_x >> 2) & 3u) != 0u) { }
    RCC_CR_x &= ~(1u << 24);                     /* PLL off */
    while (RCC_CR_x & (1u << 25)) { }
    /* HSE=24 : M=12 ->2MHz ; N=96 ->VCO 192MHz ; P=/4 ->48MHz ; Q=4 ->48MHz */
    RCC_PLLCFGR_x = 12u | (96u << 6) | (1u << 16) | (1u << 22) | (4u << 24);
    RCC_CFGR_x &= ~((0xFu << 4) | (7u << 10) | (7u << 13));   /* HPRE=/1, APB1/2=/1 */
    RCC_CR_x |= (1u << 24);                      /* PLL on */
    while (!(RCC_CR_x & (1u << 25))) { }
    RCC_CFGR_x = (RCC_CFGR_x & ~3u) | 2u;        /* SW = PLL */
    while (((RCC_CFGR_x >> 2) & 3u) != 2u) { }
    g_hclk = 48000000u;
}

uint32_t clock_sysclk_src(void) { return (RCC_CFGR_x >> 2) & 3u; }

/* delay ms basé sur SysTick (horloge processeur courante) */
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
