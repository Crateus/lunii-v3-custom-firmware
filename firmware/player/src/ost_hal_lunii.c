/* Implémentation de system/ost_hal.h d'Open Story Teller pour la carte
 * Lunii v3 (STM32F730Z8), exécution XIP depuis la QSPI @0x90000000.
 *
 * Confiance par bloc (voir dumps/MEMORY) :
 *   Système (horloge/delay/putc) ... confirmé
 *   SPI4 transport écran ........... pins confirmées (PE12/PE14 AF5)
 *   Contrôle écran (PE10/11/13/15) . pins confirmées, RÔLES provisoires (Phase 2 RE)
 *   Rétroéclairage PE9/TIM1 ........ confirmé (ici : GPIO on/off simple)
 *   SD ............................. SDMMC2 (API SPI d'OST NON applicable → Phase 3)
 *   Audio .......................... bus inconnu → stub (Phase 5)
 *   Boutons ........................ pins candidates → stub (Phase 6)
 */
#include "stm32f730.h"
#include "ost_hal.h"
#include <stddef.h>

/* ============================================================
 *  Broches de contrôle écran — RÔLES CONFIRMÉS par RE du dump
 *  (init @0x08007a90, envoi cmd @0x0800790c, envoi data @0x08007880) :
 *    PE11 = DC  (0 = commande, 1 = donnée)
 *    PE15 = CS  (0 = sélectionné)
 *    PE13 = RST (impulsion bas 50 ms au reset)
 *    PE10 = AUX (sortie, non basculée dans l'init écran — enable rétro ? à sonder live)
 *    PE9  = rétroéclairage (TIM1_CH1 ; ici GPIO on/off)
 *  Contrôleur = ILI9341 (commandes 0xCB/0xCF/0xE8…, adressage 0x2A/0x2B/0x2C/0x36).
 * ============================================================ */
#define DISP_CTRL_PORT   GPIOE_BASE
#define DISP_PIN_DC      11
#define DISP_PIN_CS      15
#define DISP_PIN_RST     13
#define DISP_PIN_AUX     10
#define DISP_PIN_BL      9

#define DISP_SPI         SPI4_BASE

/* -------- helpers GPIO -------- */
static inline void gpio_mode(uint32_t base, uint32_t pin, uint32_t mode)
{
    uint32_t s = pin * 2u;
    GPIO_MODER(base) = (GPIO_MODER(base) & ~(3u << s)) | (mode << s);
}
static inline void gpio_af(uint32_t base, uint32_t pin, uint32_t af)
{
    gpio_mode(base, pin, 2u);                      /* 10 = fonction alternée */
    GPIO_OTYPER(base) &= ~(1u << pin);             /* push-pull */
    uint32_t s2 = pin * 2u;
    GPIO_OSPEEDR(base) = (GPIO_OSPEEDR(base) & ~(3u << s2)) | (3u << s2); /* very high */
    GPIO_PUPDR(base) &= ~(3u << s2);
    if (pin < 8u) {
        uint32_t sh = pin * 4u;
        GPIO_AFRL(base) = (GPIO_AFRL(base) & ~(0xFu << sh)) | (af << sh);
    } else {
        uint32_t sh = (pin - 8u) * 4u;
        GPIO_AFRH(base) = (GPIO_AFRH(base) & ~(0xFu << sh)) | (af << sh);
    }
}
static inline void gpio_out(uint32_t base, uint32_t pin)
{
    gpio_mode(base, pin, 1u);                      /* 01 = sortie */
    GPIO_OTYPER(base) &= ~(1u << pin);
}
static inline void gpio_write(uint32_t base, uint32_t pin, int v)
{
    GPIO_BSRR(base) = v ? (1u << pin) : (1u << (pin + 16u));
}
static inline int gpio_read(uint32_t base, uint32_t pin)
{
    return (GPIO_IDR(base) >> pin) & 1u;
}

/* ============================================================
 *  SYSTÈME
 * ============================================================ */
static void clock_init(void)
{
    /* On reste sur HSI 16 MHz (le bootloader custom tourne déjà ainsi).
       Rien à faire : HSI est l'horloge par défaut après reset. */
}

/* Active l'I-cache du Cortex-M7 : indispensable en XIP QSPI (sinon chaque fetch
   d'instruction repasse par la flash externe -> exécution ~50x plus lente).
   Sûr : l'I-cache ne cache que les instructions, pas les données/périphériques. */
static void icache_enable(void)
{
    __asm volatile("dsb" ::: "memory");
    __asm volatile("isb" ::: "memory");
    SCB_ICIALLU = 0;                    /* invalide tout l'I-cache */
    __asm volatile("dsb" ::: "memory");
    __asm volatile("isb" ::: "memory");
    SCB_CCR |= SCB_CCR_IC;              /* active l'I-cache */
    __asm volatile("dsb" ::: "memory");
    __asm volatile("isb" ::: "memory");
}

/* flux SPI : pousse un octet en n'attendant que la place FIFO (TXE), sans
   attendre la fin de transmission -> laisse le FIFO TX se remplir (pipeline). */
static inline void spi_push(uint8_t b)
{
    while (!(SPI_SR(DISP_SPI) & SPI_SR_TXE)) { }
    SPI_DR8(DISP_SPI) = b;
}
/* à appeler en fin de bloc : attend que tout soit sorti avant de relever CS. */
static inline void spi_flush(void)
{
    while (SPI_SR(DISP_SPI) & SPI_SR_BSY) { }
}

static void systick_init(void)
{
    SYST_RVR = (SYS_HCLK_HZ / 1000u) - 1u;         /* 1 ms */
    SYST_CVR = 0;
    SYST_CSR = SYST_CSR_CLKSOURCE | SYST_CSR_ENABLE; /* pas d'IRQ : polling */
    DEMCR    |= DEMCR_TRCENA;
    DWT_CYCCNT = 0;
    DWT_CTRL  |= DWT_CTRL_CYCCNT;
}

static void uart4_init(void)
{
    RCC_AHB1ENR |= RCC_GPIOA_EN;
    RCC_APB1ENR |= RCC_UART4_EN;
    gpio_af(GPIOA_BASE, 0, 8);                      /* PA0 = UART4_TX AF8 */
    USART_BRR(UART4_BASE) = SYS_HCLK_HZ / 115200u;  /* 16e6/115200 ~= 139 */
    USART_CR1(UART4_BASE) = USART_CR1_TE | USART_CR1_UE;
}

void system_putc(char ch)
{
    while (!(USART_ISR(UART4_BASE) & USART_ISR_TXE)) { }
    USART_TDR(UART4_BASE) = (uint8_t)ch;
}

void ost_system_delay_ms(uint32_t delay)
{
    while (delay--) {
        while (!(SYST_CSR & SYST_CSR_COUNTFLAG)) { } /* lecture efface le flag */
    }
}

void ost_system_stopwatch_start(void) { DWT_CYCCNT = 0; }
uint32_t ost_system_stopwatch_stop(void) { return DWT_CYCCNT / (SYS_HCLK_HZ / 1000u); }

static void display_spi_init(void)
{
    RCC_AHB1ENR |= RCC_GPIOE_EN;
    RCC_APB2ENR |= RCC_SPI4_EN;
    /* lignes SPI4 : SCK=PE12, MOSI=PE14 (AF5). Pas de MISO (write-only). */
    gpio_af(GPIOE_BASE, 12, 5);
    gpio_af(GPIOE_BASE, 14, 5);
    /* broches de contrôle en sortie + rétroéclairage */
    gpio_out(DISP_CTRL_PORT, DISP_PIN_DC);
    gpio_out(DISP_CTRL_PORT, DISP_PIN_CS);
    gpio_out(DISP_CTRL_PORT, DISP_PIN_RST);
    gpio_out(DISP_CTRL_PORT, DISP_PIN_AUX);
    gpio_out(DISP_CTRL_PORT, DISP_PIN_BL);
    gpio_write(DISP_CTRL_PORT, DISP_PIN_CS, 1);    /* CS repos haut */
    gpio_write(DISP_CTRL_PORT, DISP_PIN_DC, 1);    /* DC repos = donnée */
    gpio_write(DISP_CTRL_PORT, DISP_PIN_AUX, 1);

    /* impulsion RESET du panneau (comme le firmware d'origine : bas ~50 ms) */
    gpio_write(DISP_CTRL_PORT, DISP_PIN_RST, 1);
    ost_system_delay_ms(10);
    gpio_write(DISP_CTRL_PORT, DISP_PIN_RST, 0);
    ost_system_delay_ms(50);
    gpio_write(DISP_CTRL_PORT, DISP_PIN_RST, 1);
    ost_system_delay_ms(50);

    /* SPI4 maître, logiciel SS, mode 0, 8 bits, BR=/4 (4 MHz @16 MHz PCLK) */
    SPI_CR1(DISP_SPI) = 0;
    SPI_CR2(DISP_SPI) = SPI_CR2_DS_8BIT | SPI_CR2_FRXTH;
    SPI_CR1(DISP_SPI) = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI
                      | (0u << SPI_CR1_BR_SHIFT);   /* BR=000 → fPCLK/2 = 8 MHz */
    SPI_CR1(DISP_SPI) |= SPI_CR1_SPE;
}

/* ---- Boutons / molette — pins confirmées (RE o-daneel/Lunii_v3.RE) ----
 *   HOME=PA2  PAUSE=PC1  OK=PC13
 *   molette : U=PD11 D=PD13 L=PD10 R=PD12
 * Polarité (actif bas/haut) non documentée → pull-up + hypothèse actif-bas, à
 * confirmer au sweep live. */
#define BTN_HOME_PORT GPIOA_BASE
#define BTN_HOME_PIN  2
#define BTN_PAUSE_PORT GPIOC_BASE
#define BTN_PAUSE_PIN 1
#define BTN_OK_PORT   GPIOC_BASE
#define BTN_OK_PIN    13
#define WH_U_PIN 11
#define WH_D_PIN 13
#define WH_L_PIN 10
#define WH_R_PIN 12

static void gpio_in_pullup(uint32_t base, uint32_t pin)
{
    gpio_mode(base, pin, 0u);                        /* 00 = entrée */
    uint32_t s2 = pin * 2u;
    GPIO_PUPDR(base) = (GPIO_PUPDR(base) & ~(3u << s2)) | (1u << s2); /* pull-up */
}

static void buttons_init(void)
{
    RCC_AHB1ENR |= RCC_GPIOA_EN | RCC_GPIOC_EN | RCC_GPIOD_EN;
    gpio_in_pullup(BTN_HOME_PORT, BTN_HOME_PIN);
    gpio_in_pullup(BTN_PAUSE_PORT, BTN_PAUSE_PIN);
    gpio_in_pullup(BTN_OK_PORT, BTN_OK_PIN);
    gpio_in_pullup(GPIOD_BASE, WH_U_PIN);
    gpio_in_pullup(GPIOD_BASE, WH_D_PIN);
    gpio_in_pullup(GPIOD_BASE, WH_L_PIN);
    gpio_in_pullup(GPIOD_BASE, WH_R_PIN);
}

/* renvoie un OU de drapeaux ost_button_t (actif-bas : pressé => bit IDR = 0) */
uint32_t lunii_buttons_read(void)
{
    uint32_t f = 0;
    if (!gpio_read(BTN_OK_PORT, BTN_OK_PIN))       f |= OST_BUTTON_OK;
    if (!gpio_read(BTN_HOME_PORT, BTN_HOME_PIN))   f |= OST_BUTTON_HOME;
    if (!gpio_read(BTN_PAUSE_PORT, BTN_PAUSE_PIN)) f |= OST_BUTTON_PAUSE;
    if (!gpio_read(GPIOD_BASE, WH_U_PIN))          f |= OST_BUTTON_VOLUME_UP;
    if (!gpio_read(GPIOD_BASE, WH_D_PIN))          f |= OST_BUTTON_VOLUME_DOWN;
    if (!gpio_read(GPIOD_BASE, WH_L_PIN))          f |= OST_BUTTON_LEFT;
    if (!gpio_read(GPIOD_BASE, WH_R_PIN))          f |= OST_BUTTON_RIGHT;
    return f;
}

void ost_system_initialize(void)
{
    clock_init();
    icache_enable();
    systick_init();
    uart4_init();
    buttons_init();
    display_spi_init();
    gpio_write(DISP_CTRL_PORT, DISP_PIN_BL, 1);     /* rétroéclairage ON */
}

/* ============================================================
 *  GPIO HAL (LED/pin debug — pas de LED confirmée : on réutilise AUX)
 * ============================================================ */
int ost_hal_gpio_get(ost_hal_gpio_t gpio)
{
    (void)gpio;
    return gpio_read(DISP_CTRL_PORT, DISP_PIN_AUX);
}
void ost_hal_gpio_set(ost_hal_gpio_t gpio, int value)
{
    (void)gpio;
    gpio_write(DISP_CTRL_PORT, DISP_PIN_AUX, value);
}

/* ============================================================
 *  ÉCRAN — transport SPI4 + lignes de contrôle
 * ============================================================ */
void ost_display_dc_high(void) { gpio_write(DISP_CTRL_PORT, DISP_PIN_DC, 1); }
void ost_display_dc_low(void)  { gpio_write(DISP_CTRL_PORT, DISP_PIN_DC, 0); }
void ost_display_ss_high(void) { gpio_write(DISP_CTRL_PORT, DISP_PIN_CS, 1); }
void ost_display_ss_low(void)  { gpio_write(DISP_CTRL_PORT, DISP_PIN_CS, 0); }

uint8_t ost_display_transfer_byte(uint8_t dat)
{
    while (!(SPI_SR(DISP_SPI) & SPI_SR_TXE)) { }
    SPI_DR8(DISP_SPI) = dat;
    while (SPI_SR(DISP_SPI) & SPI_SR_BSY) { }
    return 0;                                       /* write-only : pas de lecture */
}

void ost_display_transfer_multi(uint8_t *buff, uint32_t btr)
{
    for (uint32_t i = 0; i < btr; i++) {
        while (!(SPI_SR(DISP_SPI) & SPI_SR_TXE)) { }
        SPI_DR8(DISP_SPI) = buff[i];
    }
    while (SPI_SR(DISP_SPI) & SPI_SR_BSY) { }
}

/* ---- ILI9341 (contrôleur confirmé par RE) ---- */
static void lcd_cmd(uint8_t c)
{
    ost_display_dc_low();  ost_display_ss_low();
    ost_display_transfer_byte(c);
    ost_display_ss_high();
}
static void lcd_dat(uint8_t d)
{
    ost_display_dc_high(); ost_display_ss_low();
    ost_display_transfer_byte(d);
    ost_display_ss_high();
}
static void lcd_window(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    uint16_t x1 = x + w - 1, y1 = y + h - 1;
    lcd_cmd(0x2A); lcd_dat(x >> 8); lcd_dat(x); lcd_dat(x1 >> 8); lcd_dat(x1);
    lcd_cmd(0x2B); lcd_dat(y >> 8); lcd_dat(y); lcd_dat(y1 >> 8); lcd_dat(y1);
    lcd_cmd(0x2C);
}

void ost_display_initialize(void)
{
    static const uint8_t seq[] = {
        /* cmd, nb_data, data... ; init ILI9341 standard (OST library/ili9341.c) */
        0x01,0,            /* SWRESET (suivi d'un delai géré ci-dessous) */
        0x28,0,            /* DISPOFF */
        0xCF,3, 0x00,0xC1,0x30,
        0xED,4, 0x64,0x03,0x12,0x81,
        0xE8,3, 0x85,0x00,0x78,
        0xCB,5, 0x39,0x2C,0x00,0x34,0x02,
        0xF7,1, 0x20,
        0xEA,2, 0x00,0x00,
        0xC0,1, 0x23,      /* PWCTR1 */
        0xC1,1, 0x10,      /* PWCTR2 */
        0xC5,2, 0x3E,0x28, /* VMCTR1 */
        0xC7,1, 0x86,      /* VMCTR2 */
        0x36,1, 0x40,      /* MADCTL : MX, ordre RGB (panneau câblé RGB, pas BGR) */
        0x3A,1, 0x55,      /* PIXFMT = 16 bits/px (RGB565) */
        0xB1,2, 0x00,0x18, /* FRMCTR1 */
        0xB6,3, 0x08,0x82,0x27,
        0xF2,1, 0x00,
        0x26,1, 0x01,      /* GAMMASET */
        0x11,0,            /* SLPOUT — sortie de veille (INDISPENSABLE) */
        0x29,0,            /* DISPON */
        0xFF              /* sentinelle */
    };
    const uint8_t *p = seq;
    while (*p != 0xFF) {
        uint8_t cmd = *p++;
        uint8_t n   = *p++;
        lcd_cmd(cmd);
        for (uint8_t i = 0; i < n; i++) lcd_dat(*p++);
        if (cmd == 0x01 || cmd == 0x11 || cmd == 0x29) ost_system_delay_ms(120);
    }
}

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{ return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }

/* une scanline de 320 px indexés (4 bits de palette : 16 entrées RGBA de 4 o) */
void ost_display_draw_h_line(uint16_t y, uint8_t *pixels, uint8_t *palette)
{
    lcd_window(0, y, 320, 1);
    ost_display_dc_high(); ost_display_ss_low();
    for (uint16_t i = 0; i < 320; i++) {
        uint8_t v = pixels[i]; if (v > 15) v = 0;
        const uint8_t *c = &palette[v * 4];
        uint16_t px = rgb565(c[0], c[1], c[2]);
        spi_push(px >> 8); spi_push(px & 0xFF);
    }
    spi_flush();
    ost_display_ss_high();
}

void ost_display_draw_h_line_rgb888(uint16_t y, const color_t *data)
{
    lcd_window(0, y, 320, 1);
    ost_display_dc_high(); ost_display_ss_low();
    for (uint16_t i = 0; i < 320; i++) {
        uint16_t px = rgb565(data[i].r, data[i].g, data[i].b);
        spi_push(px >> 8); spi_push(px & 0xFF);
    }
    spi_flush();
    ost_display_ss_high();
}

/* ---- Blit plein écran en flux continu (une seule fenêtre, rapide) ----
 * lunii_blit_begin() puis N*lunii_blit_px() (320*240) puis lunii_blit_end().
 * Évite 240 reconfigurations de fenêtre -> transition nette, pas de balayage visible. */
void lunii_blit_begin(void)
{
    lcd_window(0, 0, 320, 240);
    ost_display_dc_high(); ost_display_ss_low();
}
void lunii_blit_px(uint8_t r, uint8_t g, uint8_t b)
{
    uint16_t px = rgb565(r, g, b);
    spi_push(px >> 8); spi_push(px & 0xFF);
}
void lunii_blit_end(void)
{
    spi_flush();
    ost_display_ss_high();
}

/* Blaste un framebuffer rgb565 déjà décodé (n pixels) en une seule rafale SPI. */
void lunii_blit_raw(const uint16_t *px, uint32_t n)
{
    lcd_window(0, 0, 320, 240);
    ost_display_dc_high(); ost_display_ss_low();
    for (uint32_t i = 0; i < n; i++) {
        uint16_t p = px[i];
        spi_push((uint8_t)(p >> 8)); spi_push((uint8_t)(p & 0xFF));
    }
    spi_flush();
    ost_display_ss_high();
}

/* remplissage plein écran d'une couleur (utilitaire de test visuel) */
void lunii_display_fill(uint16_t color)
{
    uint8_t hi = color >> 8, lo = color & 0xFF;
    lcd_window(0, 0, 320, 240);
    ost_display_dc_high(); ost_display_ss_low();
    for (uint32_t i = 0; i < 320u * 240u; i++) {
        spi_push(hi); spi_push(lo);
    }
    spi_flush();
    ost_display_ss_high();
}

/* ============================================================
 *  SD — API SPI d'OST NON applicable (notre carte = SDMMC2 4-bit).
 *  Phase 3 : diskio FatFS dédié SDMMC2 ; ces stubs restent neutres.
 * ============================================================ */
void ost_hal_sdcard_set_slow_clock(void) { }
void ost_hal_sdcard_set_fast_clock(void) { }
void ost_hal_sdcard_cs_high(void) { }
void ost_hal_sdcard_cs_low(void) { }
void ost_hal_sdcard_spi_exchange(const uint8_t *buffer, uint8_t *out, uint32_t size)
{ (void)buffer; (void)out; (void)size; }
void ost_hal_sdcard_spi_write(const uint8_t *buffer, uint32_t size)
{ (void)buffer; (void)size; }
void ost_hal_sdcard_spi_read(uint8_t *out, uint32_t size)
{ (void)out; (void)size; }
uint8_t ost_hal_sdcard_get_presence(void) { return 0; }

/* ============================================================
 *  AUDIO — bus inconnu (Phase 5)
 * ============================================================ */
void ost_hal_audio_new_frame(const void *buffer, int size) { (void)buffer; (void)size; }

/* ============================================================
 *  Extension locale (hors contrat OST) : rétroéclairage
 * ============================================================ */
void lunii_backlight(int on) { gpio_write(DISP_CTRL_PORT, DISP_PIN_BL, on); }
