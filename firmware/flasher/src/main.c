/* Flasher QSPI résident en RAM — pilote la QUADSPI en mode INDIRECT pour
 * effacer/programmer la flash externe (0x90000000), là où le driver stmqspi
 * d'OpenOCD échoue (statut non-standard de cette puce : JEDEC 22 00 20,
 * erase 4K 0x20 refusé, program via driver sans effet).
 *
 * Convention (adresses fixes hors région linker, posées par OpenOCD) :
 *   payload à  0x20020000 (binaire brut à écrire en QSPI, offset 0)
 *   longueur à 0x2003FF08
 *   résultat à 0x2003FF00  (0 = en cours, 0xF1A5D09E = terminé OK)
 *
 * Init QUADSPI (GPIO/CR/DCR) clonée du bootloader d'origine (voir fw-boot).
 */
#include <stdint.h>

#define REG(a) (*(volatile uint32_t *)(a))

#define RCC_AHB1ENR  REG(0x40023830)
#define RCC_AHB3ENR  REG(0x40023838)

#define QUADSPI_CR   REG(0xA0001000)
#define QUADSPI_DCR  REG(0xA0001004)
#define QUADSPI_SR   REG(0xA0001008)
#define QUADSPI_FCR  REG(0xA000100C)
#define QUADSPI_DLR  REG(0xA0001010)
#define QUADSPI_CCR  REG(0xA0001014)
#define QUADSPI_AR   REG(0xA0001018)
#define QUADSPI_DR_B (*(volatile uint8_t *)0xA0001020)

#define GPIOB_BASE   0x40020400u
#define GPIOE_BASE   0x40021000u
#define GPIOF_BASE   0x40021400u

#define CR_VAL   0x00400f11u
#define DCR_VAL  0x00150000u
#define CCR_MMAP 0x0f20256bu   /* FMODE=11 memory-mapped, quad, instr 0x6B */

/* SR bits */
#define SR_TCF   (1u << 1)
#define SR_BUSY  (1u << 5)

/* champs CCR */
#define CCR_IMODE1  (1u << 8)    /* instruction sur 1 ligne */
#define CCR_ADMODE1 (1u << 10)   /* adresse sur 1 ligne */
#define CCR_AD24    (2u << 12)   /* ADSIZE = 24 bits */
#define CCR_DMODE1  (1u << 24)   /* data sur 1 ligne */
#define CCR_FREAD   (1u << 26)   /* FMODE = 01 (indirect read) */

#define PARAM_LEN   REG(0x2003FF08)
#define PARAM_OFF   REG(0x2003FF04)   /* offset destination en QSPI (aligné 64K) */
#define RESULT      REG(0x2003FF00)
#define SRC         ((const uint8_t *)0x20020000)

static void gpio_af(uint32_t base, uint32_t pin, uint32_t af)
{
    volatile uint32_t *MODER   = (volatile uint32_t *)(base + 0x00);
    volatile uint32_t *OTYPER  = (volatile uint32_t *)(base + 0x04);
    volatile uint32_t *OSPEEDR = (volatile uint32_t *)(base + 0x08);
    volatile uint32_t *PUPDR   = (volatile uint32_t *)(base + 0x0C);
    volatile uint32_t *AFR     = (volatile uint32_t *)(base + 0x20);
    uint32_t s2 = pin * 2u;
    *MODER   = (*MODER   & ~(3u << s2)) | (2u << s2);
    *OTYPER &= ~(1u << pin);
    *OSPEEDR = (*OSPEEDR & ~(3u << s2)) | (3u << s2);
    *PUPDR  &= ~(3u << s2);
    uint32_t sh = (pin & 7u) * 4u;
    AFR[pin >> 3] = (AFR[pin >> 3] & ~(0xFu << sh)) | (af << sh);
}

static void qspi_init(void)
{
    RCC_AHB1ENR |= (1u << 1) | (1u << 4) | (1u << 5); (void)RCC_AHB1ENR;
    gpio_af(GPIOB_BASE, 2, 9);
    gpio_af(GPIOB_BASE, 6, 10);
    gpio_af(GPIOF_BASE, 8, 10);
    gpio_af(GPIOF_BASE, 9, 10);
    gpio_af(GPIOE_BASE, 2, 9);
    gpio_af(GPIOF_BASE, 6, 9);
    RCC_AHB3ENR |= (1u << 1); (void)RCC_AHB3ENR;
    QUADSPI_DCR = DCR_VAL;
    QUADSPI_CR  = CR_VAL;              /* EN + prescaler */
    /* purge d'un éventuel transfert laissé en cours */
    QUADSPI_CR |= (1u << 1);           /* ABORT */
    while (QUADSPI_CR & (1u << 1)) { }
    while (QUADSPI_SR & SR_BUSY) { }
}

static void qspi_wait_busy(void) { while (QUADSPI_SR & SR_BUSY) { } }
static void qspi_wait_tcf(void)  { while (!(QUADSPI_SR & SR_TCF)) { } }
static void qspi_clr_tcf(void)   { QUADSPI_FCR = SR_TCF; }

/* commande instruction seule (ex. WREN 0x06) — déclenchée à l'écriture de CCR */
static void qspi_cmd(uint32_t instr)
{
    qspi_wait_busy();
    QUADSPI_CCR = instr | CCR_IMODE1;
    qspi_wait_tcf();
    qspi_clr_tcf();
}

/* lecture d'un registre de statut (1 octet) */
static uint8_t qspi_rdsr(uint32_t instr)
{
    qspi_wait_busy();
    QUADSPI_DLR = 0;
    QUADSPI_CCR = instr | CCR_IMODE1 | CCR_DMODE1 | CCR_FREAD;
    qspi_wait_tcf();
    uint8_t v = QUADSPI_DR_B;
    qspi_clr_tcf();
    return v;
}

static void qspi_wait_wip(void) { while (qspi_rdsr(0x05) & 1u) { } }

static void qspi_erase64k(uint32_t addr)
{
    qspi_cmd(0x06);                                   /* WREN */
    qspi_wait_busy();
    QUADSPI_CCR = 0xD8u | CCR_IMODE1 | CCR_ADMODE1 | CCR_AD24; /* FMODE=00 write */
    QUADSPI_AR  = addr;                               /* déclenche */
    qspi_wait_tcf();
    qspi_clr_tcf();
    qspi_wait_wip();
}

static void qspi_pp(uint32_t addr, const uint8_t *d, uint32_t n)
{
    qspi_cmd(0x06);                                   /* WREN */
    qspi_wait_busy();
    QUADSPI_DLR = n - 1u;
    QUADSPI_CCR = 0x02u | CCR_IMODE1 | CCR_ADMODE1 | CCR_AD24 | CCR_DMODE1; /* FMODE=00 */
    QUADSPI_AR  = addr;                               /* déclenche la phase adresse */
    for (uint32_t i = 0; i < n; i++) {
        while (((QUADSPI_SR >> 8) & 0x3Fu) >= 32u) { } /* attend de la place FIFO */
        QUADSPI_DR_B = d[i];
    }
    qspi_wait_tcf();
    qspi_clr_tcf();
    qspi_wait_wip();
}

static void qspi_mmap(void)
{
    qspi_wait_busy();
    QUADSPI_CCR = CCR_MMAP;            /* réarme la lecture memory-mapped */
}

int main(void)
{
    REG(0xE000ED08) = 0x20000000u;     /* VTOR -> table du flasher (faute capturée en RAM) */
    RESULT = 0u;
    qspi_init();

    uint32_t len  = PARAM_LEN;
    uint32_t dest = PARAM_OFF;         /* offset QSPI, aligné 64K */
    qspi_erase64k(dest);               /* efface le secteur 64K visé */

    uint32_t i = 0;
    while (i < len) {
        uint32_t n = len - i;
        if (n > 256u) n = 256u;        /* une page de 256 o max, alignée */
        qspi_pp(dest + i, SRC + i, n);
        i += n;
    }

    qspi_mmap();
    RESULT = 0xF1A5D09Eu;              /* terminé */
    for (;;) { }
}
