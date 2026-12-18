/* esptest — premier contact avec l'ESP32 (modem ESP-AT) via UART8.
 * Envoie "AT" puis "AT+GMR", capture les réponses, les laisse en RAM pour relecture SWD.
 *
 * Signature @0x2003FF00 :
 *   FF00 magic 0x05E59A01
 *   FF04 octets reçus après "AT"
 *   FF08 4 premiers octets de la réponse AT (ASCII LE)
 *   FF0C octets reçus après "AT+GMR"
 *   FF10 adresse du buffer de capture (à dumper)
 *   FF14 longueur totale capturée
 *   FF18 1 si "OK" trouvé dans la capture, sinon 0
 *   FF90 vivant
 * Buffer capture : @ cap[] (adresse en FF10), ASCII brut des réponses ESP.
 */
#include "stm32f730.h"
#include "ost_hal.h"
#include "esp_uart.h"

#define SIG(off) REG32(0x2003FF00u + (off))
extern void lunii_display_fill(uint16_t color);

static uint8_t cap[1024];

static int find_ok(const uint8_t *b, uint32_t n){
    for (uint32_t i = 0; i + 1 < n; i++)
        if (b[i]=='O' && b[i+1]=='K') return 1;
    return 0;
}

int main(void){
    ost_system_initialize();
    SIG(0x00)=0x05E59A01u;
    ost_display_initialize();
    lunii_display_fill(0x001F);                 /* bleu = en cours */

    esp_uart_init();
    esp_power_on();                             /* PB0/PB1 haut : alimente/enable l'ESP */

    /* 1) écoute la bannière de boot ESP-AT ("ready") pendant 2 s */
    uint32_t nb = esp_read(cap, sizeof(cap), 2000);
    SIG(0x04)=nb;

    /* 2) AT -> attend "OK" */
    uint32_t off = (nb < sizeof(cap)) ? nb : sizeof(cap);
    esp_puts("AT\r\n");
    uint32_t n1 = esp_read(cap+off, sizeof(cap)-off, 500);
    SIG(0x08)=n1;
    off += n1; if(off>sizeof(cap)) off=sizeof(cap);

    /* 3) AT+GMR -> version du firmware ESP-AT */
    esp_puts("AT+GMR\r\n");
    uint32_t n2 = esp_read(cap+off, sizeof(cap)-off, 1000);
    off += n2; if(off>sizeof(cap)) off=sizeof(cap);

    SIG(0x0C)=n2;
    SIG(0x10)=(uint32_t)cap;
    SIG(0x14)=off;
    SIG(0x18)=(uint32_t)find_ok(cap, off);

    lunii_display_fill((nb||n1||n2) ? 0x07E0 : 0xF800);   /* vert si on a reçu qqch */
    for(uint32_t n=0;;n++){ SIG(0x90)=n; ost_system_delay_ms(500); }
}
