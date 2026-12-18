/* Définitions registres minimales STM32F730Z8 — strictement ce dont le port
 * OST Lunii v3 a besoin. Bases et bits vérifiés sur RM0431 (STM32F72x/73x).
 *
 * Brochage matériel RELEVÉ par RE du firmware d'origine (voir dumps/ + MEMORY) :
 *   QUADSPI : CLK=PB2/AF9 NCS=PB6/AF10 IO0=PF8/AF10 IO1=PF9/AF10 IO2=PE2/AF9 IO3=PF6/AF9
 *             (déjà mappée @0x90000000 par le bootloader custom avant de sauter ici)
 *   Écran   : SPI4  SCK=PE12/AF5  MOSI=PE14/AF5  (write-only)
 *             contrôle = PE10/PE11/PE13/PE15 (sorties, rôles DC/CS/RST à confirmer Phase 2)
 *             rétroéclairage = PE9/TIM1_CH1 (AF1)
 *   Carte SD: SDMMC2 4-bit  CK=PD6 CMD=PD7 D0=PG9 D1=PG10 D2=PG11(AF10) D3=PG12  (AF11)
 *   Debug   : UART4_TX = PA0/AF8
 */
#ifndef STM32F730_H
#define STM32F730_H

#include <stdint.h>

#define REG32(a) (*(volatile uint32_t *)(a))

/* ---- RCC (0x40023800) ---- */
#define RCC_BASE      0x40023800u
#define RCC_AHB1ENR   REG32(RCC_BASE + 0x30)   /* GPIOA..H = bits 0..7 */
#define RCC_AHB3ENR   REG32(RCC_BASE + 0x38)   /* QSPIEN = bit1 */
#define RCC_APB1ENR   REG32(RCC_BASE + 0x40)   /* UART4EN = bit19 */
#define RCC_APB2ENR   REG32(RCC_BASE + 0x44)   /* TIM1EN = bit0, SPI4EN = bit13 */

#define RCC_GPIOA_EN  (1u << 0)
#define RCC_GPIOB_EN  (1u << 1)
#define RCC_GPIOC_EN  (1u << 2)
#define RCC_GPIOD_EN  (1u << 3)
#define RCC_GPIOE_EN  (1u << 4)
#define RCC_GPIOF_EN  (1u << 5)
#define RCC_GPIOG_EN  (1u << 6)
#define RCC_GPIOH_EN  (1u << 7)

#define RCC_TIM1_EN   (1u << 0)
#define RCC_SPI4_EN   (1u << 13)
#define RCC_UART4_EN  (1u << 19)

/* ---- GPIO ---- offsets communs ---- */
#define GPIOA_BASE    0x40020000u
#define GPIOB_BASE    0x40020400u
#define GPIOC_BASE    0x40020800u
#define GPIOD_BASE    0x40020C00u
#define GPIOE_BASE    0x40021000u
#define GPIOF_BASE    0x40021400u
#define GPIOG_BASE    0x40021800u
#define GPIOH_BASE    0x40021C00u

#define GPIO_MODER(b)   REG32((b) + 0x00)
#define GPIO_OTYPER(b)  REG32((b) + 0x04)
#define GPIO_OSPEEDR(b) REG32((b) + 0x08)
#define GPIO_PUPDR(b)   REG32((b) + 0x0C)
#define GPIO_IDR(b)     REG32((b) + 0x10)
#define GPIO_ODR(b)     REG32((b) + 0x14)
#define GPIO_BSRR(b)    REG32((b) + 0x18)
#define GPIO_AFRL(b)    REG32((b) + 0x20)
#define GPIO_AFRH(b)    REG32((b) + 0x24)

/* ---- SPI4 (0x40013400) ---- */
#define SPI4_BASE     0x40013400u
#define SPI_CR1(b)    REG32((b) + 0x00)
#define SPI_CR2(b)    REG32((b) + 0x04)
#define SPI_SR(b)     REG32((b) + 0x08)
#define SPI_DR(b)     REG32((b) + 0x0C)
#define SPI_DR8(b)    (*(volatile uint8_t *)((b) + 0x0C))
/* CR1 */
#define SPI_CR1_CPHA      (1u << 0)
#define SPI_CR1_CPOL      (1u << 1)
#define SPI_CR1_MSTR      (1u << 2)
#define SPI_CR1_BR_SHIFT  3
#define SPI_CR1_SPE       (1u << 6)
#define SPI_CR1_SSI       (1u << 8)
#define SPI_CR1_SSM       (1u << 9)
/* CR2 : DS=taille data (0111b=8 bits), FRXTH seuil RXNE 8 bits */
#define SPI_CR2_DS_8BIT   (0x7u << 8)
#define SPI_CR2_FRXTH     (1u << 12)
/* SR */
#define SPI_SR_RXNE   (1u << 0)
#define SPI_SR_TXE    (1u << 1)
#define SPI_SR_BSY    (1u << 7)

/* ---- UART4 (0x40004C00) — layout USART F7 ---- */
#define UART4_BASE    0x40004C00u
#define USART_CR1(b)  REG32((b) + 0x00)
#define UART8_BASE    0x40007C00u
#define RCC_UART8_EN  (1u << 31)      /* APB1ENR */
#define USART_BRR(b)  REG32((b) + 0x0C)
#define USART_ISR(b)  REG32((b) + 0x1C)
#define USART_ICR(b)  REG32((b) + 0x20)
#define USART_ICR_ORECF (1u << 3)
#define USART_RDR(b)  REG32((b) + 0x24)
#define USART_TDR(b)  REG32((b) + 0x28)
#define USART_CR1_UE  (1u << 0)
#define USART_CR1_RE  (1u << 2)
#define USART_CR1_TE  (1u << 3)
#define USART_ISR_RXNE (1u << 5)
#define USART_ISR_TC  (1u << 6)
#define USART_ISR_TXE (1u << 7)

/* ---- SDMMC2 (0x40011C00) — adaptateur SD/SDIO STM32F7 ---- */
#define SDMMC2_BASE   0x40011C00u
#define SDMMC_POWER(b)  REG32((b) + 0x00)
#define SDMMC_CLKCR(b)  REG32((b) + 0x04)
#define SDMMC_ARG(b)    REG32((b) + 0x08)
#define SDMMC_CMD(b)    REG32((b) + 0x0C)
#define SDMMC_RESPCMD(b)REG32((b) + 0x10)
#define SDMMC_RESP1(b)  REG32((b) + 0x14)
#define SDMMC_RESP2(b)  REG32((b) + 0x18)
#define SDMMC_RESP3(b)  REG32((b) + 0x1C)
#define SDMMC_RESP4(b)  REG32((b) + 0x20)
#define SDMMC_DTIMER(b) REG32((b) + 0x24)
#define SDMMC_DLEN(b)   REG32((b) + 0x28)
#define SDMMC_DCTRL(b)  REG32((b) + 0x2C)
#define SDMMC_DCOUNT(b) REG32((b) + 0x30)
#define SDMMC_STA(b)    REG32((b) + 0x34)
#define SDMMC_ICR(b)    REG32((b) + 0x38)
#define SDMMC_MASK(b)   REG32((b) + 0x3C)
#define SDMMC_FIFOCNT(b)REG32((b) + 0x48)
#define SDMMC_FIFO(b)   REG32((b) + 0x80)
/* STA */
#define SDMMC_STA_CCRCFAIL (1u<<0)
#define SDMMC_STA_DCRCFAIL (1u<<1)
#define SDMMC_STA_CTIMEOUT (1u<<2)
#define SDMMC_STA_DTIMEOUT (1u<<3)
#define SDMMC_STA_TXUNDERR (1u<<4)
#define SDMMC_STA_RXOVERR  (1u<<5)
#define SDMMC_STA_CMDREND  (1u<<6)
#define SDMMC_STA_CMDSENT  (1u<<7)
#define SDMMC_STA_DATAEND  (1u<<8)
#define SDMMC_STA_DBCKEND  (1u<<10)
#define SDMMC_STA_TXFIFOHE (1u<<14)
#define SDMMC_STA_RXFIFOHF (1u<<15)
#define SDMMC_STA_TXFIFOF  (1u<<16)
#define SDMMC_STA_TXFIFOE  (1u<<18)
#define SDMMC_STA_RXDAVL   (1u<<21)
#define SDMMC_ICR_STATIC   0x4005FFu
/* CMD */
#define SDMMC_CMD_WAITRESP_SHORT (1u<<6)
#define SDMMC_CMD_WAITRESP_LONG  (3u<<6)
#define SDMMC_CMD_CPSMEN         (1u<<10)
/* CLKCR */
#define SDMMC_CLKCR_CLKEN   (1u<<8)
#define SDMMC_CLKCR_WIDBUS_4 (1u<<11)   /* 01 = 4 bits */
#define SDMMC_CLKCR_HWFC_EN (1u<<14)    /* contrôle de flux matériel */
/* DCTRL */
#define SDMMC_DCTRL_DTEN    (1u<<0)
#define SDMMC_DCTRL_DTDIR   (1u<<1)      /* 1 = carte -> contrôleur (lecture) */
#define SDMMC_DCTRL_DBLK_512 (9u<<4)     /* 2^9 = 512 o */

#define RCC_SDMMC2_EN  (1u << 7)         /* RCC_APB2ENR bit7 */
#define RCC_DCKCFGR2   REG32(RCC_BASE + 0x90)  /* offset 0x90 vérifié en live (0x94 = réservé) */
#define DCKCFGR2_SDMMC2SEL (1u << 29)    /* 1 = horloge noyau = SYSCLK (sinon 48 MHz) */

/* ---- SysTick (0xE000E010) ---- */
#define SYST_CSR   REG32(0xE000E010)
#define SYST_RVR   REG32(0xE000E014)
#define SYST_CVR   REG32(0xE000E018)
#define SYST_CSR_ENABLE    (1u << 0)
#define SYST_CSR_CLKSOURCE (1u << 2)
#define SYST_CSR_COUNTFLAG (1u << 16)

/* ---- DWT (compteur de cycles, pour le chrono) ---- */
#define DWT_CTRL    REG32(0xE0001000)
#define DWT_CYCCNT  REG32(0xE0001004)
#define DEMCR       REG32(0xE000EDFC)
#define DEMCR_TRCENA    (1u << 24)
#define DWT_CTRL_CYCCNT (1u << 0)

/* ---- Cache Cortex-M7 (SCB) ---- */
#define SCB_CCR     REG32(0xE000ED14)
#define SCB_ICIALLU REG32(0xE000EF50)   /* invalidate all I-cache */
#define SCB_CCR_IC  (1u << 17)          /* Instruction cache enable */

/* Horloge système retenue en Phase 1 : HSI 16 MHz, pas de PLL (démarrage sûr,
 * identique au bootloader custom). _HCLK_HZ sert au calcul des délais/BRR. */
#define SYS_HCLK_HZ   16000000u

#endif /* STM32F730_H */
