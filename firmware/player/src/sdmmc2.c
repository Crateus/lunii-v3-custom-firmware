/* Driver SDMMC2 4-bit (lecture seule) pour Lunii v3 / STM32F730.
 *
 * NON TESTÉ SUR MATÉRIEL — écrit d'après RM0431 + séquence SD standard.
 * À valider/déboguer lors de la session de flash (le firmware d'origine fait
 * "SDMMC2 init / FATFS mounted", donc le câblage et la séquence doivent tenir).
 *
 * Brochage (RE) : CK=PD6 CMD=PD7 D0=PG9 D1=PG10 D2=PG11(AF10) D3=PG12 — AF11,
 * pull-up, very-high. Horloge noyau SDMMC = SYSCLK (HSI 16 MHz, pas de PLL48).
 */
#include "stm32f730.h"
#include "sdmmc2.h"

#define SD      SDMMC2_BASE

/* Horloge noyau SDMMC = SYSCLK. Par défaut 16 MHz ; réglable à l'exécution via
   sd_set_core_hz() (le build intégré passe à 96 MHz en mode USB). */
#ifndef SD_CORE_HZ
#define SD_CORE_HZ  SYS_HCLK_HZ      /* 16 MHz */
#endif
static uint32_t s_core_hz = SD_CORE_HZ;
void sd_set_core_hz(uint32_t hz) { if (hz) s_core_hz = hz; }

/* CLKDIV : f = SDMMCCLK / (CLKDIV + 2). Init <=400 kHz, run ~4 MHz (fiable en poll). */
#define CLKDIV_SLOW  ((s_core_hz / 400000u) - 2u)     /* ~400 kHz */
#define CLKDIV_FAST  ((s_core_hz / 4000000u) - 2u)    /* ~4 MHz   */

static uint8_t  s_sdhc;              /* 1 = adressage par bloc */
static uint16_t s_rca;              /* adresse relative carte */
static uint32_t s_blocks;           /* capacité en blocs */
static int      s_ready;

extern void ost_system_delay_ms(uint32_t);

static void sd_gpio_init(void)
{
    RCC_AHB1ENR |= RCC_GPIOD_EN | RCC_GPIOG_EN; (void)RCC_AHB1ENR;
    /* helper AF local : AF11 sauf D2=PG11 en AF10 */
    static const struct { uint32_t base, pin, af; } p[] = {
        { GPIOD_BASE, 6, 11 }, { GPIOD_BASE, 7, 11 },     /* CK, CMD */
        { GPIOG_BASE, 9, 11 }, { GPIOG_BASE, 10, 11 },    /* D0, D1 */
        { GPIOG_BASE, 11, 10 }, { GPIOG_BASE, 12, 11 },   /* D2(AF10), D3 */
    };
    for (unsigned i = 0; i < 6; i++) {
        uint32_t b = p[i].base, pin = p[i].pin, af = p[i].af, s2 = pin * 2u;
        GPIO_MODER(b)   = (GPIO_MODER(b)   & ~(3u << s2)) | (2u << s2);  /* AF */
        GPIO_OTYPER(b) &= ~(1u << pin);
        GPIO_OSPEEDR(b) = (GPIO_OSPEEDR(b) & ~(3u << s2)) | (3u << s2);  /* very high */
        GPIO_PUPDR(b)   = (GPIO_PUPDR(b)   & ~(3u << s2)) | (1u << s2);  /* pull-up */
        if (pin < 8u) GPIO_AFRL(b) = (GPIO_AFRL(b) & ~(0xFu << (pin*4u)))      | (af << (pin*4u));
        else          GPIO_AFRH(b) = (GPIO_AFRH(b) & ~(0xFu << ((pin-8u)*4u))) | (af << ((pin-8u)*4u));
    }
}

/* Envoi d'une commande. resp: 0=aucune, 1=courte (R1/R3/R6/R7), 3=longue (R2).
 * ignore_crc : pour R3 (ACMD41) dont la réponse n'a pas de CRC valide. */
static sd_status_t sd_cmd(uint8_t idx, uint32_t arg, int resp, int ignore_crc)
{
    SDMMC_ICR(SD) = SDMMC_ICR_STATIC;
    SDMMC_ARG(SD) = arg;
    uint32_t c = idx | SDMMC_CMD_CPSMEN;
    if (resp == 1) c |= SDMMC_CMD_WAITRESP_SHORT;
    else if (resp == 3) c |= SDMMC_CMD_WAITRESP_LONG;
    SDMMC_CMD(SD) = c;

    uint32_t guard = 1000000u;
    if (resp == 0) {
        while (!(SDMMC_STA(SD) & (SDMMC_STA_CMDSENT | SDMMC_STA_CTIMEOUT)) && --guard) { }
    } else {
        while (!(SDMMC_STA(SD) & (SDMMC_STA_CMDREND | SDMMC_STA_CTIMEOUT | SDMMC_STA_CCRCFAIL)) && --guard) { }
    }
    uint32_t sta = SDMMC_STA(SD);
    SDMMC_ICR(SD) = SDMMC_ICR_STATIC;
    if (guard == 0) return SD_ERR_TIMEOUT;
    if (sta & SDMMC_STA_CTIMEOUT) return SD_ERR_TIMEOUT;
    if ((sta & SDMMC_STA_CCRCFAIL) && !ignore_crc) return SD_ERR_CRC;
    return SD_OK;
}

sd_status_t sd_init(void)
{
    s_ready = 0; s_sdhc = 0; s_rca = 0; s_blocks = 0;

    RCC_APB2ENR   |= RCC_SDMMC2_EN; (void)RCC_APB2ENR;
    RCC_DCKCFGR2  |= DCKCFGR2_SDMMC2SEL;         /* horloge noyau = SYSCLK */
    sd_gpio_init();

    SDMMC_POWER(SD) = 0x3u;                      /* alim ON */
    SDMMC_CLKCR(SD) = CLKDIV_SLOW | SDMMC_CLKCR_CLKEN;
    ost_system_delay_ms(2);

    if (sd_cmd(0, 0, 0, 0) != SD_OK) return SD_ERR_NOCARD;       /* CMD0 GO_IDLE */

    /* CMD8 : tension + pattern. Pas de réponse => carte v1 (rare ici). */
    int v2 = (sd_cmd(8, 0x1AA, 1, 0) == SD_OK && (SDMMC_RESP1(SD) & 0xFF) == 0xAA);

    /* ACMD41 jusqu'à sortie d'init (bit31) */
    uint32_t guard = 100000u;
    uint32_t ocr = 0;
    do {
        if (sd_cmd(55, 0, 1, 0) != SD_OK) return SD_ERR_RESP;    /* APP_CMD, RCA=0 */
        /* HCS=bit30 si v2 ; fenêtre tension 3.2-3.4V */
        sd_cmd(41, (v2 ? 0x40000000u : 0) | 0x00FF8000u, 1, 1);  /* R3 : CRC ignoré */
        ocr = SDMMC_RESP1(SD);
    } while (!(ocr & 0x80000000u) && --guard);
    if (guard == 0) return SD_ERR_TIMEOUT;
    s_sdhc = (ocr & 0x40000000u) ? 1 : 0;                        /* CCS */

    if (sd_cmd(2, 0, 3, 0) != SD_OK) return SD_ERR_RESP;         /* ALL_SEND_CID (R2) */
    if (sd_cmd(3, 0, 1, 0) != SD_OK) return SD_ERR_RESP;         /* SEND_RELATIVE_ADDR */
    s_rca = (uint16_t)(SDMMC_RESP1(SD) >> 16);

    /* CSD -> capacité (CSD v2 : C_SIZE sur RESP, (C_SIZE+1)*1024 blocs) */
    if (sd_cmd(9, (uint32_t)s_rca << 16, 3, 0) == SD_OK) {
        uint32_t csd1 = SDMMC_RESP2(SD), csd2 = SDMMC_RESP3(SD);
        uint32_t csize = ((csd1 & 0x3Fu) << 16) | (csd2 >> 16);
        s_blocks = (csize + 1u) * 1024u;
    }

    if (sd_cmd(7, (uint32_t)s_rca << 16, 1, 0) != SD_OK) return SD_ERR_RESP; /* SELECT */

    /* bus 4 bits : ACMD6 arg=2 */
    if (sd_cmd(55, (uint32_t)s_rca << 16, 1, 0) != SD_OK) return SD_ERR_RESP;
    if (sd_cmd(6, 2, 1, 0) != SD_OK) return SD_ERR_RESP;
    SDMMC_CLKCR(SD) = CLKDIV_FAST | SDMMC_CLKCR_CLKEN | SDMMC_CLKCR_WIDBUS_4
                    | SDMMC_CLKCR_HWFC_EN;

    if (!s_sdhc) sd_cmd(16, 512, 1, 0);                          /* SET_BLOCKLEN (SDSC) */

    s_ready = 1;
    return SD_OK;
}

sd_status_t sd_read_block(uint32_t lba, uint8_t *buf)
{
    if (!s_ready) return SD_ERR_NOCARD;
    uint32_t addr = s_sdhc ? lba : (lba * 512u);

    SDMMC_DTIMER(SD) = 0x00FFFFFFu;
    SDMMC_DLEN(SD)   = 512;
    SDMMC_ICR(SD)    = SDMMC_ICR_STATIC;
    SDMMC_DCTRL(SD)  = SDMMC_DCTRL_DBLK_512 | SDMMC_DCTRL_DTDIR | SDMMC_DCTRL_DTEN;

    if (sd_cmd(17, addr, 1, 0) != SD_OK) return SD_ERR_RESP;     /* READ_SINGLE_BLOCK */

    uint32_t *p = (uint32_t *)buf;
    uint32_t n = 0, guard = 4000000u;
    while (--guard) {
        uint32_t sta = SDMMC_STA(SD);
        if (sta & (SDMMC_STA_DCRCFAIL | SDMMC_STA_DTIMEOUT | SDMMC_STA_RXOVERR)) {
            SDMMC_ICR(SD) = SDMMC_ICR_STATIC;
            return (sta & SDMMC_STA_DTIMEOUT) ? SD_ERR_TIMEOUT : SD_ERR_CRC;
        }
        if ((sta & SDMMC_STA_RXDAVL) && n < 128u) {
            p[n++] = SDMMC_FIFO(SD);                /* vide mot par mot tant qu'il y en a */
        } else if (sta & SDMMC_STA_DATAEND) {
            break;                                  /* transfert terminé */
        }
    }
    /* draine un éventuel reliquat après DATAEND */
    while ((SDMMC_STA(SD) & SDMMC_STA_RXDAVL) && n < 128u) p[n++] = SDMMC_FIFO(SD);
    SDMMC_ICR(SD) = SDMMC_ICR_STATIC;
    if (guard == 0) return SD_ERR_TIMEOUT;
    return (n == 128u) ? SD_OK : SD_ERR_TIMEOUT;
}

/* Attend que la carte quitte l'état PROGRAMMING (busy) après écriture.
 * CMD13 (SEND_STATUS) : bit8=READY_FOR_DATA, bits12:9=état courant (7=PRG, 4=TRAN). */
static sd_status_t sd_wait_ready(void)
{
    uint32_t guard = 2000000u;
    do {
        if (sd_cmd(13, (uint32_t)s_rca << 16, 1, 0) != SD_OK) return SD_ERR_RESP;
        uint32_t st = SDMMC_RESP1(SD);
        if ((st & (1u << 8)) && ((st >> 9) & 0xFu) != 7u) return SD_OK;  /* prêt, pas en PRG */
    } while (--guard);
    return SD_ERR_TIMEOUT;
}

sd_status_t sd_write_block(uint32_t lba, const uint8_t *buf)
{
    if (!s_ready) return SD_ERR_NOCARD;
    uint32_t addr = s_sdhc ? lba : (lba * 512u);

    /* carte prête à recevoir ? */
    if (sd_wait_ready() != SD_OK) return SD_ERR_TIMEOUT;

    /* CMD24 WRITE_BLOCK d'abord : la carte passe en état "receive data" */
    if (sd_cmd(24, addr, 1, 0) != SD_OK) return SD_ERR_RESP;

    /* puis armer le chemin de données en écriture (DTDIR=0 = contrôleur -> carte) */
    SDMMC_DTIMER(SD) = 0x00FFFFFFu;
    SDMMC_DLEN(SD)   = 512;
    SDMMC_ICR(SD)    = SDMMC_ICR_STATIC;
    SDMMC_DCTRL(SD)  = SDMMC_DCTRL_DBLK_512 | SDMMC_DCTRL_DTEN;

    const uint32_t *p = (const uint32_t *)buf;
    uint32_t n = 0, guard = 8000000u;
    while (--guard) {
        uint32_t sta = SDMMC_STA(SD);
        if (sta & (SDMMC_STA_DCRCFAIL | SDMMC_STA_DTIMEOUT | SDMMC_STA_TXUNDERR)) {
            SDMMC_ICR(SD) = SDMMC_ICR_STATIC;
            return (sta & SDMMC_STA_DTIMEOUT) ? SD_ERR_TIMEOUT : SD_ERR_CRC;
        }
        if (n < 128u && !(sta & SDMMC_STA_TXFIFOF)) {
            SDMMC_FIFO(SD) = p[n++];                /* HWFC_EN évite l'underrun */
        } else if (sta & SDMMC_STA_DATAEND) {
            break;                                  /* tout envoyé + accepté */
        }
    }
    SDMMC_ICR(SD) = SDMMC_ICR_STATIC;
    if (guard == 0) return SD_ERR_TIMEOUT;

    /* attendre la fin de la programmation interne (busy) */
    return sd_wait_ready();
}

uint32_t sd_block_count(void) { return s_blocks; }
int      sd_is_ready(void)    { return s_ready; }
