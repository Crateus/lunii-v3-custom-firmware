/* audiowav — joue /test.wav depuis la SD via DAC(PA4)+DMA1 S5+TIM6.
 * Streaming double-buffer par POLLING du NDTR (pas d'ISR). WAV PCM 16-bit mono/stéréo.
 * Conversion 16-bit signé -> 12-bit DAC : u = (sample + 0x8000) >> 4.
 *
 * Signature @0x2003FF00 : FF00 magic 0x0571Ad10  FF04 f_mount  FF08 code
 *   (0=ok fini,1=pas de wav,2=open,3=pas de data,4=fmt)  FF0C Fs  FF10 ARR
 *   FF14 channels  FF18 data_size  FF1C octets joués  FF20 refills  FF90 vivant
 */
#include "stm32f730.h"
#include "ost_hal.h"
#include "ff.h"

#define SIG(off) REG32(0x2003FF00u + (off))
extern void lunii_display_fill(uint16_t color);

#define RCC_AHB1ENR_R REG32(0x40023830u)
#define RCC_APB1ENR_R REG32(0x40023840u)
#define DACEN (1u<<29)
#define DMA1EN (1u<<21)
#define TIM6EN (1u<<4)
#define DAC_CR_R     REG32(0x40007400u)
#define TIM6_CR1_R REG32(0x40001000u)
#define TIM6_CR2_R REG32(0x40001004u)
#define TIM6_PSC_R REG32(0x40001028u)
#define TIM6_ARR_R REG32(0x4000102Cu)
#define DMA1_HIFCR_R  REG32(0x40026000u + 0x0C)
#define DMA1_S5CR_R   REG32(0x40026000u + 0x88)
#define DMA1_S5NDTR_R REG32(0x40026000u + 0x8C)
#define DMA1_S5PAR_R  REG32(0x40026000u + 0x90)
#define DMA1_S5M0AR_R REG32(0x40026000u + 0x94)
#define DMA1_S5FCR_R  REG32(0x40026000u + 0x9C)

#define TIM6_CLK_HZ 16000000u   /* hypothèse ; recalibrer si pitch faux */
#define BLK   512u              /* échantillons par demi-buffer */
#define TOTAL (2u*BLK)
static uint16_t dbuf[TOTAL];    /* buffer circulaire DMA (valeurs 12-bit) */
static uint8_t  rbuf[BLK*2*2];  /* lecture fichier : max stéréo 16-bit */

static FATFS g_fs; static FIL g_f;
static uint32_t g_fs_hz, g_ch, g_data_left, g_played, g_refills;

static uint16_t leu16(const uint8_t*p){return (uint16_t)(p[0]|(p[1]<<8));}
static uint32_t leu32(const uint8_t*p){return p[0]|(p[1]<<8)|(p[2]<<16)|((uint32_t)p[3]<<24);}

/* remplit une moitié (half=0 premier, 1 second) depuis le fichier.
 * Renvoie 0 si fin de données atteinte. */
static int fill_half(int half){
    uint16_t *dst = dbuf + (half ? BLK : 0);
    UINT br=0;
    uint32_t want_bytes = BLK * 2u * (g_ch==2?2u:1u);
    if(g_data_left==0){ for(uint32_t i=0;i<BLK;i++) dst[i]=2048; return 0; }
    if(want_bytes > g_data_left) want_bytes = g_data_left;
    if(f_read(&g_f, rbuf, want_bytes, &br)!=FR_OK || br==0){
        for(uint32_t i=0;i<BLK;i++) dst[i]=2048; g_data_left=0; return 0;
    }
    g_data_left -= br; g_played += br;
    uint32_t idx=0, got = (g_ch==2) ? (br/4u) : (br/2u);
    for(uint32_t i=0;i<BLK;i++){
        if(i<got){
            int16_t s = (int16_t)leu16(&rbuf[idx]); idx += (g_ch==2?4u:2u);
            dst[i] = (uint16_t)(((int32_t)s + 0x8000) >> 4);  /* -> 0..4095 */
        } else {
            dst[i]=2048;  /* complément (dernier bloc) */
        }
    }
    g_refills++;
    return (g_data_left>0);
}

int main(void){
    ost_system_initialize();
    SIG(0x00)=0x0571AD10u;
    ost_display_initialize();
    lunii_display_fill(0x001F);  /* bleu = en cours */

    SIG(0x04)=(uint32_t)f_mount(&g_fs,"",1);

    UINT br; uint8_t hdr[44];
    if(f_open(&g_f,"/test.wav",FA_READ)!=FR_OK){ SIG(0x08)=2; goto err; }
    if(f_read(&g_f,hdr,12,&br)!=FR_OK){ SIG(0x08)=2; goto err; }
    /* parcours des chunks pour trouver 'fmt ' puis 'data' */
    uint8_t ch[8];
    g_ch=1; g_fs_hz=16000; g_data_left=0;
    for(;;){
        if(f_read(&g_f,ch,8,&br)!=FR_OK || br!=8){ SIG(0x08)=3; goto err; }
        uint32_t sz=leu32(&ch[4]);
        if(ch[0]=='f'&&ch[1]=='m'&&ch[2]=='t'&&ch[3]==' '){
            uint8_t fmt[16]; UINT n=sz>16?16:sz;
            if(f_read(&g_f,fmt,n,&br)!=FR_OK){ SIG(0x08)=4; goto err; }
            g_ch  = leu16(&fmt[2]);
            g_fs_hz = leu32(&fmt[4]);
            if(sz>n) f_lseek(&g_f, f_tell(&g_f)+(sz-n));
        } else if(ch[0]=='d'&&ch[1]=='a'&&ch[2]=='t'&&ch[3]=='a'){
            g_data_left = sz; break;
        } else {
            f_lseek(&g_f, f_tell(&g_f)+sz + (sz&1));  /* skip + padding */
        }
    }
    SIG(0x0C)=g_fs_hz; SIG(0x14)=g_ch; SIG(0x18)=g_data_left;

    /* horloges + PA4 analogique */
    RCC_AHB1ENR_R |= RCC_GPIOA_EN|DMA1EN;
    RCC_APB1ENR_R |= DACEN|TIM6EN; (void)RCC_APB1ENR_R;
    GPIO_MODER(GPIOA_BASE) |= (3u<<8);

    /* TIM6 à Fs du WAV */
    uint32_t arr = (TIM6_CLK_HZ + g_fs_hz/2) / g_fs_hz; if(arr<2) arr=2; arr-=1;
    TIM6_PSC_R=0; TIM6_ARR_R=arr; TIM6_CR2_R=(2u<<4);
    SIG(0x10)=arr;

    /* pré-remplir les deux moitiés */
    fill_half(0); fill_half(1);

    /* DMA1 Stream5 Ch7 circulaire -> DAC_DHR12R1 */
    DMA1_S5CR_R=0; while(DMA1_S5CR_R&1u){}
    DMA1_HIFCR_R=0x0F400000u;
    DMA1_S5PAR_R=0x40007408u; DMA1_S5M0AR_R=(uint32_t)dbuf; DMA1_S5NDTR_R=TOTAL;
    DMA1_S5FCR_R=0;
    DMA1_S5CR_R=(7u<<25)|(1u<<13)|(1u<<11)|(1u<<10)|(1u<<8)|(1u<<6);
    DMA1_S5CR_R|=1u;
    DAC_CR_R=(1u<<12)|(1u<<2)|(1u<<0);   /* DMAEN|TEN|EN, TSEL=TIM6 */
    TIM6_CR1_R=1u;                        /* GO */

    /* streaming par polling : remplir la moitié NON jouée */
    int last_half=-1, done=0; uint32_t guard=0;
    while(!done){
        uint32_t pos = TOTAL - DMA1_S5NDTR_R;   /* échantillon en cours de lecture DMA */
        int play_half = (pos>=BLK)?1:0;
        int fill = play_half ^ 1;               /* remplir l'autre */
        if(fill!=last_half){
            if(!fill_half(fill)) {
                /* plus de données : laisser jouer le reste puis stop */
                done=1;
            }
            last_half=fill;
        }
        SIG(0x1C)=g_played; SIG(0x20)=g_refills; SIG(0x90)=guard++;
    }
    /* laisser le dernier buffer s'écouler */
    ost_system_delay_ms(200);
    TIM6_CR1_R=0; DMA1_S5CR_R=0;
    SIG(0x08)=0;
    lunii_display_fill(0x07E0);  /* vert = terminé OK */
    for(uint32_t n=0;;n++){ SIG(0x90)=0x10000u|n; ost_system_delay_ms(500); }

err:
    for(;;){ lunii_display_fill(0xF800); ost_system_delay_ms(400); }
}
