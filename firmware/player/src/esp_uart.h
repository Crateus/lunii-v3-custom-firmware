#ifndef ESP_UART_H
#define ESP_UART_H
#include <stdint.h>

void     esp_power_on(void);                             /* PB0/PB1 haut : alimente/enable l'ESP */
void     esp_uart_init(void);
void     esp_putc(uint8_t c);
void     esp_puts(const char *s);
int      esp_getc(uint32_t guard);                       /* octet reçu, -1 si rien */
uint32_t esp_read(uint8_t *buf, uint32_t max, uint32_t ms);/* collecte pendant ms, renvoie n */
void     esp_drain(uint32_t ms);                         /* jette ce qui arrive pendant ms */

#endif
