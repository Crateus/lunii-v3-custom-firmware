/* audiotest — confirme que l'ampli PAM8019 est TOUJOURS alimenté (pas de broche enable).
 * On ne touche AUCUNE broche candidate. On génère la tonalité 400 Hz via DAC(PA4)+DMA1 S5+TIM6
 * puis on ALTERNE tonalité ON (écran rouge, TIM6 CEN=1) / OFF (écran noir, TIM6 CEN=0).
 *   - rouge sonore + noir silencieux  => ampli always-on, son piloté par le DAC seul. PARFAIT.
 *   - son continu (rouge ET noir)     => le son ne vient pas du DAC (à revoir).
 *
 * Signature @0x2003FF00 : FF00 magic 0x0571D1C2  FF04 DAC_CR  FF08 DMA1_S5CR  FF0C ARR
 *   FF10 compteur  FF14 NDTR  FF1C phase(1=ON/0=OFF)
 */
#include "stm32f730.h"
#include "ost_hal.h"

#define SIG(off) REG32(0x2003FF00u + (off))
extern void lunii_display_fill(uint16_t color);

#define RCC_AHB1ENR_R REG32(0x40023830u)
#define RCC_APB1ENR_R REG32(0x40023840u)
#define DACEN   (1u<<29)
#define DMA1EN  (1u<<21)
#define TIM6EN  (1u<<4)

#define DAC_CR_R      REG32(0x40007400u)
#define TIM6_CR1_R  REG32(0x40001000u)
#define TIM6_CR2_R  REG32(0x40001004u)
#define TIM6_PSC_R  REG32(0x40001028u)
#define TIM6_ARR_R  REG32(0x4000102Cu)
#define DMA1_HIFCR_R  REG32(0x40026000u + 0x0C)
#define DMA1_S5CR_R   REG32(0x40026000u + 0x88)
#define DMA1_S5NDTR_R REG32(0x40026000u + 0x8C)
#define DMA1_S5PAR_R  REG32(0x40026000u + 0x90)
#define DMA1_S5M0AR_R REG32(0x40026000u + 0x94)
#define DMA1_S5FCR_R  REG32(0x40026000u + 0x9C)

#define NSAMP 50
static uint16_t sine[NSAMP];
static void build_sine(void){
    static const int16_t q[NSAMP] = {
        0,214,425,630,826,1011,1182,1336,1472,1587,
        1680,1750,1795,1816,1811,1781,1727,1649,1548,1427,
        1286,1128,956,771,577,376,171,-36,-242,-445,
        -642,-830,-1007,-1171,-1318,-1447,-1557,-1645,-1711,-1753,
        -1771,-1764,-1733,-1677,-1598,-1497,-1375,-1235,-1079,-909 };
    for(int i=0;i<NSAMP;i++){ int v=2048+q[i]; if(v<0)v=0; if(v>4095)v=4095; sine[i]=(uint16_t)v; }
}

int main(void){
    ost_system_initialize();
    SIG(0x00)=0x0571D1C2u;
    build_sine();

    RCC_AHB1ENR_R |= RCC_GPIOA_EN|DMA1EN;
    RCC_APB1ENR_R |= DACEN|TIM6EN;
    (void)RCC_APB1ENR_R;

    GPIO_MODER(GPIOA_BASE) |= (3u<<8);   /* PA4 analogique */

    TIM6_PSC_R = 0; TIM6_ARR_R = 799;    /* Fs 20 kHz */
    TIM6_CR2_R = (2u<<4);                /* TRGO sur update */
    SIG(0x0C)=TIM6_ARR_R;

    DMA1_S5CR_R = 0; while(DMA1_S5CR_R & 1u){}
    DMA1_HIFCR_R = 0x0F400000u;
    DMA1_S5PAR_R  = 0x40007408u;
    DMA1_S5M0AR_R = (uint32_t)sine;
    DMA1_S5NDTR_R = NSAMP;
    DMA1_S5FCR_R  = 0;
    DMA1_S5CR_R = (7u<<25)|(1u<<13)|(1u<<11)|(1u<<10)|(1u<<8)|(1u<<6);
    DMA1_S5CR_R |= 1u;
    SIG(0x08)=DMA1_S5CR_R;

    DAC_CR_R = (1u<<12)|(0u<<3)|(1u<<2)|(1u<<0);
    SIG(0x04)=DAC_CR_R;

    ost_display_initialize();

    for(uint32_t n=0;;n++){
        /* tonalité ON : TIM6 démarre, écran rouge */
        TIM6_CR1_R = 1u;
        lunii_display_fill(0xF800);
        SIG(0x1C)=1; SIG(0x10)=n; SIG(0x14)=DMA1_S5NDTR_R;
        ost_system_delay_ms(3000);
        /* tonalité OFF : TIM6 stop (plus de trigger DAC), écran noir */
        TIM6_CR1_R = 0u;
        lunii_display_fill(0x0000);
        SIG(0x1C)=0;
        ost_system_delay_ms(3000);
    }
}
