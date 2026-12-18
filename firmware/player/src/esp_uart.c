/* esp_uart — lien UART8 vers l'ESP32 (modem ESP-AT) de la Lunii v3.
 * PE1 = UART8_TX, PE0 = UART8_RX, AF8, 115200 bauds (PCLK1 = HCLK = 16 MHz).
 * Config calquée sur le HAL_UART_MspInit du firmware d'origine (dump QSPI).
 */
#include "stm32f730.h"
#include "esp_uart.h"

extern void ost_system_delay_ms(uint32_t);

#define ESP_UART UART8_BASE

static void gpio_af_pp(uint32_t base, uint32_t pin, uint32_t af)
{
    uint32_t s2 = pin * 2u;
    GPIO_MODER(base)   = (GPIO_MODER(base)   & ~(3u << s2)) | (2u << s2);   /* AF */
    GPIO_OTYPER(base) &= ~(1u << pin);                                      /* push-pull */
    GPIO_OSPEEDR(base) = (GPIO_OSPEEDR(base) & ~(3u << s2)) | (3u << s2);   /* very high */
    GPIO_PUPDR(base)   =  GPIO_PUPDR(base)   & ~(3u << s2);                 /* no pull */
    if (pin < 8u) GPIO_AFRL(base) = (GPIO_AFRL(base) & ~(0xFu << (pin*4u)))      | (af << (pin*4u));
    else          GPIO_AFRH(base) = (GPIO_AFRH(base) & ~(0xFu << ((pin-8u)*4u))) | (af << ((pin-8u)*4u));
}

/* Alimente / sort de reset l'ESP32 : PB0 et PB1 à l'état haut (séquence du firmware
 * d'origine, trouvée juste après l'init UART8 : HAL_GPIO_WritePin(GPIOB,PIN0|PIN1,SET)). */
void esp_power_on(void)
{
    RCC_AHB1ENR |= RCC_GPIOB_EN; (void)RCC_AHB1ENR;
    for (uint32_t pin = 0; pin <= 1; pin++) {
        uint32_t s2 = pin * 2u;
        GPIO_MODER(GPIOB_BASE)   = (GPIO_MODER(GPIOB_BASE)   & ~(3u << s2)) | (1u << s2); /* sortie */
        GPIO_OTYPER(GPIOB_BASE) &= ~(1u << pin);                                           /* push-pull */
        GPIO_OSPEEDR(GPIOB_BASE) = (GPIO_OSPEEDR(GPIOB_BASE) & ~(3u << s2)) | (1u << s2);  /* medium */
        GPIO_PUPDR(GPIOB_BASE)   =  GPIO_PUPDR(GPIOB_BASE)   & ~(3u << s2);                /* no pull */
    }
    /* cycle power/reset : both bas -> délai -> both haut (état stable de l'origine) */
    GPIO_BSRR(GPIOB_BASE) = ((1u<<0)|(1u<<1)) << 16;    /* PB0,PB1 bas */
    ost_system_delay_ms(300);
    GPIO_BSRR(GPIOB_BASE) = (1u<<0) | (1u<<1);          /* PB0,PB1 haut -> boot ESP */
}

void esp_uart_init(void)
{
    RCC_AHB1ENR |= RCC_GPIOE_EN;  (void)RCC_AHB1ENR;
    RCC_APB1ENR |= RCC_UART8_EN;  (void)RCC_APB1ENR;
    gpio_af_pp(GPIOE_BASE, 1, 8);                 /* PE1 = TX */
    gpio_af_pp(GPIOE_BASE, 0, 8);                 /* PE0 = RX */

    USART_CR1(ESP_UART) = 0;                      /* désactive avant config */
    USART_BRR(ESP_UART) = SYS_HCLK_HZ / 115200u;  /* 16e6/115200 ≈ 139 */
    USART_CR1(ESP_UART) = USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;
}

void esp_putc(uint8_t c)
{
    uint32_t g = 2000000u;
    while (!(USART_ISR(ESP_UART) & USART_ISR_TXE) && --g) { }
    USART_TDR(ESP_UART) = c;
}

void esp_puts(const char *s)
{
    while (*s) esp_putc((uint8_t)*s++);
    uint32_t g = 2000000u;
    while (!(USART_ISR(ESP_UART) & USART_ISR_TC) && --g) { }  /* vide le shift register */
}

/* lit un octet, -1 si rien sous `us_guard` boucles */
int esp_getc(uint32_t guard)
{
    while (--guard) {
        if (USART_ISR(ESP_UART) & USART_ISR_RXNE) return (int)(USART_RDR(ESP_UART) & 0xFF);
    }
    return -1;
}

/* collecte les octets reçus pendant `ms` millisecondes (BORNÉ : au plus ~64 o/ms,
 * ne boucle jamais indéfiniment même si la ligne reçoit en continu). */
uint32_t esp_read(uint8_t *buf, uint32_t max, uint32_t ms)
{
    uint32_t n = 0;
    for (uint32_t t = 0; t < ms; t++) {
        for (int k = 0; k < 64; k++) {             /* draine au plus 64 o par ms */
            if (USART_ISR(ESP_UART) & USART_ISR_RXNE) {
                uint8_t c = (uint8_t)(USART_RDR(ESP_UART) & 0xFF);
                if (n < max) buf[n++] = c;
            } else break;
        }
        USART_ICR(ESP_UART) = USART_ICR_ORECF;     /* purge un éventuel overrun */
        ost_system_delay_ms(1);
    }
    return n;
}

void esp_drain(uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t++) {
        for (int k = 0; k < 64; k++) {
            if (USART_ISR(ESP_UART) & USART_ISR_RXNE) (void)USART_RDR(ESP_UART);
            else break;
        }
        USART_ICR(ESP_UART) = USART_ICR_ORECF;
        ost_system_delay_ms(1);
    }
}
