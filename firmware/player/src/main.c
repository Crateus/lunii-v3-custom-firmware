/* fw-player — Phase 5c : pack MULTI-NŒUDS navigable à la molette (affichage framebuffer).
 * VM chip32 exécute story.c32 (3 nœuds + fin). syscall 1 : décode l'image en RAM
 * (invisible) puis blaste en une rafale SPI. syscall 2 : wait_nav_event() décode la
 * molette (quadrature PD10/PD12 -> LEFT 0x20 / RIGHT 0x40) + OK (PC13 -> 0x01), anti-rebond.
 *
 * Signature (ST-Link) :
 *   FF00 magic 0x0571055C  FF04 f_mount  FF08 code  FF0C taille story.c32
 *   FF10 nb media  FF14 nb wait  FF18 dernier event R0  FF1C instrCount
 *   FF20 UUID  FF48 dernière image  FF78 image WxH  FF7C transitions/pas  FF90 vivant
 */
#include "stm32f730.h"
#include "ost_hal.h"
#include "ff.h"
#include "mini_qoi.h"
#include "chip32_vm.h"
#include "sdmmc2.h"
#include "font_bitmap.h"

#define SIG(off)   REG32(0x2003FF00u + (off))
extern void lunii_display_fill(uint16_t color);
extern void lunii_blit_raw(const uint16_t *px, uint32_t n);

/* --- USB (fw-player intégré : mode drive si USB branché) --- */
extern int  usb_vbus_present(void);
extern void usb_switch_96mhz(void);
extern void usb_gpio_clock(void);
extern int  usb_hse_enable(void);
extern int  usb_core_connect(uint32_t sel, uint32_t dspd);
extern void usb_poll(void);

/* ---- audio : DAC canal1 (PA4) + DMA1 Stream5 Ch7 + TIM6 ; ampli PAM8019 always-on ---- */
#define RCC_AHB1ENR_R REG32(0x40023830u)
#define RCC_APB1ENR_R REG32(0x40023840u)
#define DAC_CR_R       REG32(0x40007400u)
#define DAC_DHR12R1_R  REG32(0x40007408u)
#define TIM6_CR1_R REG32(0x40001000u)
#define TIM6_CR2_R REG32(0x40001004u)
#define TIM6_ARR_R REG32(0x4000102Cu)
#define TIM6_PSC_R REG32(0x40001028u)
#define DMA1_HIFCR_R  REG32(0x40026000u+0x0C)
#define DMA1_S5CR_R   REG32(0x40026000u+0x88)
#define DMA1_S5NDTR_R REG32(0x40026000u+0x8C)
#define DMA1_S5PAR_R  REG32(0x40026000u+0x90)
#define DMA1_S5M0AR_R REG32(0x40026000u+0x94)
#define DMA1_S5FCR_R  REG32(0x40026000u+0x9C)
#define AU_TIMCLK 16000000u
#define AU_BLK    512u
#define AU_TOTAL  (2u*AU_BLK)

#define GPIOD_IDR_ADDR 0x40020C10u
#define GPIOC_IDR_ADDR 0x40020810u
#define WHEEL_DIV    1
#define WHEEL_STABLE 2
#define OK_STABLE    20

static inline uint16_t rgb565i(uint8_t r,uint8_t g,uint8_t b){
    return (uint16_t)(((r&0xF8)<<8)|((g&0xFC)<<3)|(b>>3));
}

static FATFS g_fs; static FIL g_f;
static mqoi_desc_t desc; static mqoi_dec_t dec;
static uint8_t fbuf[512];
static uint16_t fb[320*240];              /* framebuffer rgb565 */

#define TLV_ARRAY 0xAB
#define TLV_OBJECT 0xE7
#define TLV_STRING 0x3D
static uint16_t leu16(const uint8_t *p){ return (uint16_t)(p[0]|(p[1]<<8)); }
static uint32_t leu32(const uint8_t *p){ return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }

static chip32_ctx_t vm;
static uint8_t rom_buf[16*1024];
static uint8_t ram_buf[8*1024];
static char    g_uuid[40], g_imgname[48];
static uint32_t n_media=0, n_wait=0, last_ev=0, img_wh=0;
static const int8_t qtab[16] = { 0,-1,1,0, 1,0,0,-1, -1,0,0,1, 0,1,-1,0 };

/* ---- bibliothèque d'histoires (parsée depuis /index.ost) ---- */
#define MAX_STORIES 48
typedef struct { char uuid[40]; char cover[48]; char sound[48]; char title[48]; } story_t;
static story_t g_lib[MAX_STORIES];
static int g_nstories = 0;

#define EV_LEFT  0x20u
#define EV_RIGHT 0x40u
#define EV_OK    0x01u
#define EV_HOME  0x10u

/* ---- état audio ---- */
static uint16_t au_dbuf[AU_TOTAL];       /* buffer circulaire DMA (valeurs 12-bit) */
static uint8_t  au_rbuf[AU_BLK*2*2];     /* lecture fichier (max stéréo 16-bit) */
static FIL      au_f;
static uint32_t au_ch=1, au_left=0, n_audio=0;
static int      au_playing=0, au_fillhalf=-1, au_drain=0;

static int tlv_read_string(char *dst,int dstmax){
    uint8_t h[3]; UINT br;
    if (f_read(&g_f,h,3,&br)!=FR_OK||br!=3||h[0]!=TLV_STRING) return -1;
    int len=leu16(&h[1]); if(len>=dstmax) return -1;
    if (f_read(&g_f,dst,(UINT)len,&br)!=FR_OK||br!=(UINT)len) return -1;
    dst[len]=0; return len;
}
static int scat(char *d,int p,const char *s){ while(*s)d[p++]=*s++; d[p]=0; return p; }

/* décode un QOI dans le framebuffer fb[] SANS l'afficher (pour composer dessus) */
static int decode_qoi(const char *path,uint32_t *w,uint32_t *h){
    UINT br;
    if (f_open(&g_f,path,FA_READ)!=FR_OK) return 2;
    mqoi_desc_init(&desc);
    if (f_read(&g_f,&desc.magic[0],14,&br)!=FR_OK||br!=14){ f_close(&g_f); return 3; }
    if (mqoi_desc_verify(&desc,w,h)!=0){ f_close(&g_f); return 3; }
    mqoi_dec_init(&dec,(*w)*(*h));
    uint32_t idx=sizeof(fbuf), n=0, total=(*w)*(*h); mqoi_rgba_t *px;
    while(!mqoi_dec_done(&dec)){
        if(idx>=sizeof(fbuf)){ if(f_read(&g_f,fbuf,sizeof(fbuf),&br)!=FR_OK||br==0) break; idx=0; }
        mqoi_dec_push(&dec,fbuf[idx++]);
        while((px=mqoi_dec_pop(&dec))!=NULL){
            if(n<total && n<320u*240u) fb[n]=rgb565i(px->r,px->g,px->b);
            n++;
        }
    }
    f_close(&g_f);
    return 0;
}
/* décode un QOI en framebuffer puis blaste en une rafale (balayage minimal) */
static int show_qoi(const char *path,uint32_t *w,uint32_t *h){
    int r=decode_qoi(path,w,h);
    if(r==0){ uint32_t total=(*w)*(*h); lunii_blit_raw(fb, total<320u*240u?total:320u*240u); }
    return r;
}

static void vm_get_name(char *dst,uint32_t addr){
    int ram=(addr&0x80000000u)!=0; addr&=0xFFFFu;
    const uint8_t *m = ram ? vm.ram.mem : vm.rom.mem;
    int i=0; while(i<46 && m[addr+i]){ dst[i]=(char)m[addr+i]; i++; } dst[i]=0;
}

static uint8_t wheel_ab(void){
    uint32_t idr=REG32(GPIOD_IDR_ADDR);
    return (uint8_t)((((idr>>10)&1u)<<1) | ((idr>>12)&1u));
}
static int ok_pressed(void){ return !(REG32(GPIOC_IDR_ADDR) & (1u<<13)); }
#define GPIOA_IDR_ADDR 0x40020010u
static int home_pressed(void){ return !(REG32(GPIOA_IDR_ADDR) & (1u<<2)); }  /* HOME=PA2 actif-bas */

/* ---- audio : init horloges une fois ---- */
static void au_init(void){
    RCC_AHB1ENR_R |= RCC_GPIOA_EN | (1u<<21);   /* GPIOA + DMA1EN */
    RCC_APB1ENR_R |= (1u<<29) | (1u<<4);          /* DACEN + TIM6EN */
    (void)RCC_APB1ENR_R;
    GPIO_MODER(GPIOA_BASE) |= (3u<<8);            /* PA4 analogique */
    TIM6_PSC_R=0; TIM6_CR2_R=(2u<<4);             /* TRGO sur update */
    DMA1_S5CR_R=0; TIM6_CR1_R=0;                  /* état connu avant 1er start */
    /* warm-up : sortir le midscale pour réveiller l'ampli / fixer le bias DC
       (sinon le tout premier son au boot est mangé par le réveil de l'étage) */
    DAC_CR_R=(1u<<0); DAC_DHR12R1_R=2048u;        /* EN, sans trigger -> DOR immédiat */
    ost_system_delay_ms(200);
    DAC_CR_R=0;
}
/* remplit une moitié depuis le fichier ; renvoie 0 s'il n'y a plus de données */
static int au_fill(int half){
    uint16_t *dst = au_dbuf + (half?AU_BLK:0); UINT br=0;
    uint32_t want = AU_BLK*2u*(au_ch==2?2u:1u);
    if(au_left==0){ for(uint32_t i=0;i<AU_BLK;i++) dst[i]=2048; return 0; }
    if(want>au_left) want=au_left;
    if(f_read(&au_f,au_rbuf,want,&br)!=FR_OK||br==0){ for(uint32_t i=0;i<AU_BLK;i++) dst[i]=2048; au_left=0; return 0; }
    au_left-=br;
    uint32_t idx=0, got=(au_ch==2)?(br/4u):(br/2u);
    for(uint32_t i=0;i<AU_BLK;i++){
        if(i<got){ int16_t s=(int16_t)leu16(&au_rbuf[idx]); idx+=(au_ch==2?4u:2u);
                   dst[i]=(uint16_t)(((int32_t)s + 0x8000) >> 4); }
        else dst[i]=2048;
    }
    return (au_left>0);
}
static void au_stop(void){
    if(!au_playing) return;
    TIM6_CR1_R=0; DMA1_S5CR_R=0; f_close(&au_f);
    au_playing=0; au_fillhalf=-1; au_drain=0;
}
static void au_start(const char *path){
    au_stop();
    if(f_open(&au_f,path,FA_READ)!=FR_OK) return;
    uint8_t h[12], ck[8]; UINT br;
    if(f_read(&au_f,h,12,&br)!=FR_OK){ f_close(&au_f); return; }
    au_ch=1; uint32_t fs=16000; au_left=0;
    for(;;){
        if(f_read(&au_f,ck,8,&br)!=FR_OK||br!=8){ f_close(&au_f); return; }
        uint32_t sz=(uint32_t)(ck[4]|(ck[5]<<8)|(ck[6]<<16)|((uint32_t)ck[7]<<24));
        if(ck[0]=='f'&&ck[1]=='m'&&ck[2]=='t'&&ck[3]==' '){
            uint8_t fmt[16]; UINT n=sz>16?16:sz;
            if(f_read(&au_f,fmt,n,&br)!=FR_OK){ f_close(&au_f); return; }
            au_ch=leu16(&fmt[2]); fs=(uint32_t)(fmt[4]|(fmt[5]<<8)|(fmt[6]<<16)|((uint32_t)fmt[7]<<24));
            if(sz>n) f_lseek(&au_f, f_tell(&au_f)+(sz-n));
        } else if(ck[0]=='d'&&ck[1]=='a'&&ck[2]=='t'&&ck[3]=='a'){ au_left=sz; break; }
        else f_lseek(&au_f, f_tell(&au_f)+sz+(sz&1));
    }
    uint32_t arr=(AU_TIMCLK+fs/2)/fs; if(arr<2)arr=2; arr-=1; TIM6_ARR_R=arr;
    au_fill(0); au_fill(1);
    DMA1_S5CR_R=0; while(DMA1_S5CR_R&1u){}
    DMA1_HIFCR_R=0x0F400000u;
    DMA1_S5PAR_R=0x40007408u; DMA1_S5M0AR_R=(uint32_t)au_dbuf; DMA1_S5NDTR_R=AU_TOTAL; DMA1_S5FCR_R=0;
    DMA1_S5CR_R=(7u<<25)|(1u<<13)|(1u<<11)|(1u<<10)|(1u<<8)|(1u<<6);
    DMA1_S5CR_R|=1u;
    DAC_CR_R=(1u<<12)|(1u<<2)|(1u<<0);   /* DMAEN|TEN|EN, TSEL=TIM6 */
    TIM6_CR1_R=1u;
    au_playing=1; au_fillhalf=-1; au_drain=0; n_audio++;
}
/* non-bloquant : recharge la moitié non jouée ; stoppe après drainage de la fin */
static void au_pump(void){
    if(!au_playing) return;
    uint32_t pos = AU_TOTAL - DMA1_S5NDTR_R;
    int fill = ((pos>=AU_BLK)?1:0) ^ 1;
    if(fill!=au_fillhalf){
        int more = au_fill(fill);
        au_fillhalf = fill;
        if(!more && au_drain==0) au_drain=3;      /* plus de data : laisser écouler la fin */
        if(au_drain>0 && --au_drain==0) au_stop();
    }
}

static uint32_t g_raw_tr=0;
/* attend un évènement de navigation selon le masque de contrôles actifs :
   bit0 OK, bit4 HOME, bit5 LEFT, bit6 RIGHT (molette), bit7 AUTOPLAY (rend 0 en fin d'audio).
   HOME est toujours honoré (échappatoire matérielle). */
#define CTL_OK   0x01u
#define CTL_HOME 0x10u
#define CTL_WHEEL 0x60u
#define CTL_AUTO 0x80u
static uint32_t wait_nav_event(uint32_t mask){
    uint8_t stable=wheel_ab(), cand=stable; uint32_t cand_ms=0, ok_ms=0, home_ms=0; int32_t accum=0;
    g_raw_tr=0;
    for(;;){
        if(mask & CTL_WHEEL){
            uint8_t w=wheel_ab();
            if(w==stable){ cand=stable; cand_ms=0; }
            else if(w==cand){
                if(++cand_ms>=WHEEL_STABLE){
                    accum += qtab[(stable<<2)|w]; stable=w; cand_ms=0; g_raw_tr++;
                    if(accum>=WHEEL_DIV) return EV_RIGHT;
                    if(accum<=-WHEEL_DIV) return EV_LEFT;
                }
            } else { cand=w; cand_ms=1; }
        }
        if((mask & CTL_OK) && ok_pressed()){ if(++ok_ms>=OK_STABLE){ while(ok_pressed()){ au_pump(); ost_system_delay_ms(5);} return EV_OK; } }
        else ok_ms=0;
        if(home_pressed()){ if(++home_ms>=OK_STABLE){ while(home_pressed()){ au_pump(); ost_system_delay_ms(5);} return EV_HOME; } }
        else home_ms=0;
        au_pump();
        if((mask & CTL_AUTO) && !au_playing) return 0;   /* fin de narration -> avance */
        ost_system_delay_ms(1);
    }
}

static uint8_t vm_syscall(chip32_ctx_t *ctx, uint8_t code){
    if(code==1){
        n_media++;
        if(ctx->registers[R0]!=0){
            vm_get_name(g_imgname, ctx->registers[R0]);
            char path[128];
            int p=scat(path,0,"/"); p=scat(path,p,g_uuid); p=scat(path,p,"/assets/");
            scat(path,p,g_imgname);
            uint32_t w=0,h=0; show_qoi(path,&w,&h); img_wh=(w<<16)|(h&0xFFFF);
            volatile char *d=(volatile char*)0x2003FF48u;
            for(int j=0;;j++){ d[j]=g_imgname[j]; if(!g_imgname[j]) break; }
            SIG(0x78)=img_wh;
        }
        /* son dans R1 : jouer le WAV (après l'affichage de l'image) */
        if(ctx->registers[R1]!=0){
            char sname[48]; vm_get_name(sname, ctx->registers[R1]);
            char sp[128]; int q=scat(sp,0,"/"); q=scat(sp,q,g_uuid); q=scat(sp,q,"/assets/"); scat(sp,q,sname);
            au_start(sp);
            SIG(0x80)=n_audio;
            { volatile char *e=(volatile char*)0x2003FFA0u; for(int j=0;;j++){ e[j]=sname[j]; if(!sname[j]) break; } }
        }
        return SYSCALL_RET_OK;
    } else if(code==2){ n_wait++; return SYSCALL_RET_WAIT_EV; }
    return SYSCALL_RET_OK;
}

/* ---- écran "mode USB" : logo trident USB dessiné dans le framebuffer ---- */
static inline void fbpx(int x,int y,uint16_t c){ if((unsigned)x<320u&&(unsigned)y<240u) fb[y*320+x]=c; }
static void fbfill(uint16_t c){ for(uint32_t i=0;i<320u*240u;i++) fb[i]=c; }
static void fbdisc(int cx,int cy,int r,uint16_t c){
    for(int dy=-r;dy<=r;dy++) for(int dx=-r;dx<=r;dx++) if(dx*dx+dy*dy<=r*r) fbpx(cx+dx,cy+dy,c);
}
static void fbrect(int x0,int y0,int w,int h,uint16_t c){
    for(int y=0;y<h;y++) for(int x=0;x<w;x++) fbpx(x0+x,y0+y,c);
}
static void fbthick(int x0,int y0,int x1,int y1,int r,uint16_t c){
    int dx=x1-x0,dy=y1-y0; int adx=dx<0?-dx:dx, ady=dy<0?-dy:dy; int steps=adx>ady?adx:ady; if(steps<1)steps=1;
    for(int i=0;i<=steps;i++) fbdisc(x0+dx*i/steps, y0+dy*i/steps, r, c);
}
static void fbtri(int ax,int ay,int bx,int by,int cx,int cy,uint16_t col){
    int minx=ax<bx?ax:bx; if(cx<minx)minx=cx; int maxx=ax>bx?ax:bx; if(cx>maxx)maxx=cx;
    int miny=ay<by?ay:by; if(cy<miny)miny=cy; int maxy=ay>by?ay:by; if(cy>maxy)maxy=cy;
    for(int y=miny;y<=maxy;y++) for(int x=minx;x<=maxx;x++){
        int w0=(bx-ax)*(y-ay)-(by-ay)*(x-ax);
        int w1=(cx-bx)*(y-by)-(cy-by)*(x-bx);
        int w2=(ax-cx)*(y-cy)-(ay-cy)*(x-cx);
        if((w0>=0&&w1>=0&&w2>=0)||(w0<=0&&w1<=0&&w2<=0)) fbpx(x,y,col);
    }
}
static void draw_usb_screen(void){
    uint16_t bg=rgb565i(22,26,52), halo=rgb565i(33,40,74), fg=rgb565i(236,239,247);
    fbfill(bg);
    fbdisc(160,118,94,halo);                 /* halo doux derrière le logo */
    fbdisc(160,196,13,fg);                   /* poignée (cercle plein, bas) */
    fbthick(160,196,160,66,5,fg);            /* tige */
    fbthick(160,70,160,52,5,fg);             /* vers la flèche */
    fbtri(160,38,150,60,170,60,fg);          /* tête de flèche (haut) */
    fbthick(160,120,122,86,5,fg);            /* branche gauche -> carré */
    fbrect(110,74,24,24,fg);                 /* carré */
    fbthick(160,138,200,104,5,fg);           /* branche droite -> cercle */
    fbdisc(202,100,12,fg);                   /* cercle */
    lunii_blit_raw(fb,320u*240u);
}

/* Mode DRIVE USB : carte exposée en Mass Storage. Ne revient pas. */
static void usb_drive_mode(void){
    SIG(0x00)=0x05D21FE0u;              /* magic "drive" */
    ost_display_initialize();
    draw_usb_screen();                  /* logo USB (SPI à 16 MHz, avant le switch) */
    usb_switch_96mhz();                 /* 96 MHz + SysTick reprogrammé */
    sd_set_core_hz(96000000u);
    SIG(0x04)=(uint32_t)sd_init();
    SIG(0x08)=sd_block_count();
    usb_gpio_clock();
    usb_hse_enable();
    usb_core_connect(5u, 0u);           /* PHY HS interne, HIGH SPEED */
    for(uint32_t n=0;;n++){ usb_poll(); if((n & 0xFFFFu)==0) SIG(0x90)=n; }
}

/* ---------- police bitmap : rendu de texte Latin-1 dans fb ---------- */
static void draw_glyph(int x,int y,unsigned char c,uint16_t col){
    if(c<FONT_FIRST) return;            /* FONT_LAST==0xFF = max d'un unsigned char */
    const unsigned char *g=&font_data[(unsigned)(c-FONT_FIRST)*FONT_H*FONT_BPR];
    for(int row=0;row<FONT_H;row++){
        unsigned bits=((unsigned)g[row*FONT_BPR]<<8)|g[row*FONT_BPR+1];
        for(int cx=0;cx<FONT_W;cx++) if(bits&(1u<<(15-cx))) fbpx(x+cx,y+row,col);
    }
}
static int str_len(const char *s){ int n=0; while(s[n])n++; return n; }
static void draw_text(int x,int y,const char *s,uint16_t col){
    while(*s){ draw_glyph(x,y,(unsigned char)*s,col); x+=FONT_W; s++; }
}
/* texte centré horizontalement, tronqué avec ".." si trop large */
static void draw_text_center(int cy,const char *s,int maxw,uint16_t col){
    char buf[48]; int n=str_len(s); int maxc=maxw/FONT_W; if(maxc>47)maxc=47;
    if(n>maxc){ int k=maxc-2; if(k<1)k=1; for(int i=0;i<k;i++)buf[i]=s[i]; buf[k]='.'; buf[k+1]='.'; buf[k+2]=0; n=k+2; }
    else { for(int i=0;i<n;i++)buf[i]=s[i]; buf[n]=0; }
    int w=n*FONT_W; int x=(320-w)/2; if(x<0)x=0;
    draw_text(x,cy,buf,col);
}
static int uitoa(unsigned v,char*b){ char t[12]; int n=0; if(!v)t[n++]='0'; while(v){t[n++]=(char)('0'+v%10);v/=10;} for(int i=0;i<n;i++)b[i]=t[n-1-i]; b[n]=0; return n; }

/* chemin "/<uuid>/assets/<name>" */
static void asset_path(char *path,const char *uuid,const char *name){
    int p=scat(path,0,"/"); p=scat(path,p,uuid); p=scat(path,p,"/assets/"); scat(path,p,name);
}

/* ---------- parse TOUTE la bibliothèque depuis /index.ost ---------- */
static int load_library(void){
    uint8_t hdr[3]; UINT br; char skip[64];
    g_nstories=0;
    if(f_open(&g_f,"/index.ost",FA_READ)!=FR_OK) return -1;
    if(f_read(&g_f,hdr,3,&br)!=FR_OK||br!=3||hdr[0]!=TLV_ARRAY){ f_close(&g_f); return -2; }
    int count=leu16(&hdr[1]);
    for(int i=0;i<count && g_nstories<MAX_STORIES;i++){
        if(f_read(&g_f,hdr,3,&br)!=FR_OK||br!=3||hdr[0]!=TLV_OBJECT) break;
        int nstr=leu16(&hdr[1]); if(nstr<3) nstr=3;   /* legacy count=0 -> 3 chaînes */
        story_t *s=&g_lib[g_nstories];
        if(tlv_read_string(s->uuid,sizeof(s->uuid))<0) break;
        if(tlv_read_string(s->cover,sizeof(s->cover))<0) break;
        if(tlv_read_string(s->sound,sizeof(s->sound))<0) break;
        s->title[0]=0;
        if(nstr>=4) tlv_read_string(s->title,sizeof(s->title));
        for(int k=4;k<nstr;k++) tlv_read_string(skip,sizeof(skip));  /* ignorer extras */
        g_nstories++;
    }
    f_close(&g_f);
    return g_nstories;
}

/* ---------- menu : couverture plein écran + bandeau titre ---------- */
static void draw_menu(int sel){
    story_t *s=&g_lib[sel];
    uint32_t w=0,h=0; int ok=0;
    if(s->cover[0]){ char cp[128]; asset_path(cp,s->uuid,s->cover); ok=(decode_qoi(cp,&w,&h)==0); }
    if(!ok) fbfill(rgb565i(20,22,40));
    /* bandeau titre en bas */
    int band=FONT_H+12, by=240-band;
    for(int y=by;y<240;y++) for(int x=0;x<320;x++) fb[y*320+x]=rgb565i(12,14,28);
    for(int x=0;x<320;x++) fb[by*320+x]=rgb565i(90,120,220);          /* liseré */
    draw_text_center(by+6, s->title[0]?s->title:"Histoire", 308, rgb565i(240,242,250));
    /* flèches gauche/droite (triangle blanc + ombre) si plusieurs histoires */
    if(g_nstories>1){
        uint16_t aw=rgb565i(255,255,255), ad=rgb565i(0,0,0);
        fbtri(16,120, 30,106, 30,134, ad);  fbtri(13,120, 27,106, 27,134, aw);
        fbtri(304,120,290,106,290,134, ad); fbtri(307,120,293,106,293,134, aw);
    }
    /* indicateur "i/n" en haut-gauche sur pastille sombre */
    char pos[16]; int pn=uitoa((unsigned)(sel+1),pos); pos[pn++]='/'; pn+=uitoa((unsigned)g_nstories,pos+pn);
    int pw=pn*FONT_W;
    for(int y=2;y<2+FONT_H+6;y++) for(int x=2;x<2+pw+8;x++) fbpx(x,y,rgb565i(12,14,28));
    draw_text(6,5,pos,rgb565i(200,210,240));
    lunii_blit_raw(fb,320u*240u);
}

/* ---------- lance une histoire ; revient au menu sur fin ou HOME ---------- */
static void play_story(int sel){
    story_t *s=&g_lib[sel];
    int i=0; for(;s->uuid[i];i++) g_uuid[i]=s->uuid[i]; g_uuid[i]=0;
    { volatile char *d=(volatile char*)0x2003FF20u; for(int j=0;;j++){ d[j]=g_uuid[j]; if(!g_uuid[j]) break; } }
    char path[128]; int p=scat(path,0,"/"); p=scat(path,p,g_uuid); scat(path,p,"/story.c32");
    if(f_open(&g_f,path,FA_READ)!=FR_OK){ SIG(0x08)=3; return; }
    UINT romsz=0;
    if(f_read(&g_f,rom_buf,sizeof(rom_buf),&romsz)!=FR_OK){ f_close(&g_f); SIG(0x08)=3; return; }
    f_close(&g_f); SIG(0x0C)=romsz;

    vm.rom.mem=rom_buf; vm.rom.size=(uint16_t)romsz; vm.rom.addr=0;
    vm.ram.mem=ram_buf; vm.ram.size=sizeof(ram_buf); vm.ram.addr=0;
    vm.stack_size=512; vm.prog_size=(uint16_t)romsz; vm.max_instr=0; vm.syscall=vm_syscall;
    chip32_initialize(&vm);

    chip32_result_t r=VM_OK; uint32_t guard=0; last_ev=0;
    for(;;){
        r=chip32_step(&vm);
        if(r==VM_FINISHED){ SIG(0x08)=0; break; }
        if(r==VM_WAIT_EVENT){
            last_ev=wait_nav_event(vm.registers[R0]); SIG(0x18)=last_ev; SIG(0x7C)=g_raw_tr;
            if(last_ev==EV_HOME) break;                 /* retour menu */
            vm.registers[R0]=last_ev;
        } else if(r!=VM_OK && r!=VM_SKIPED){ SIG(0x08)=0x100u|(uint32_t)r; break; }
        if(++guard>2000000u){ SIG(0x08)=0x200u; break; }
        SIG(0x10)=n_media; SIG(0x14)=n_wait; SIG(0x1C)=vm.instrCount;
    }
    /* laisser le dernier son s'écouler sauf sortie par HOME */
    if(last_ev!=EV_HOME){ uint32_t g=0; while(au_playing && ++g<20000u){ au_pump(); ost_system_delay_ms(1); } }
    au_stop();
}

/* ---------- interpréteur de pack STUdio (table compacte, cf. tools/studio2ost.py) ----------
   story.pack (LE) : [0]u32 magic 'PACK'(0x4B434150) [4]u16 ver [6]u16 nStages [8]u16 nActions
   [10]u16 root [12]u16 nOptions [14]u16 strlen ; puis stages[nStages]*16o :
     u16 imgOff(0xFFFF=0) u16 audOff u16 okAction(0xFFFF) u16 okOpt u16 homeAction u16 homeOpt
     u8 ctl(b0 ok,b1 home,b2 wheel,b3 autoplay) u8 pad u16 rsv ;
   puis actions[nActions]*4o : u16 optStart u16 nOpt ; puis options[nOptions] u16 stageIdx ; puis strpool. */
static int play_pack(const char *uuid){
    char path[160]; int p=scat(path,0,"/"); p=scat(path,p,uuid); scat(path,p,"/story.pack");
    UINT sz=0;
    if(f_open(&g_f,path,FA_READ)!=FR_OK) return -1;
    if(f_read(&g_f,rom_buf,sizeof(rom_buf),&sz)!=FR_OK){ f_close(&g_f); return -2; }
    f_close(&g_f);
    uint8_t *b=rom_buf;
    if(leu32(b)!=0x4B434150u){ SIG(0x08)=0x400u; return -3; }
    uint16_t nStages=leu16(b+6), nActions=leu16(b+8), root=leu16(b+10), nOpts=leu16(b+12);
    uint8_t *stages=b+16;
    uint8_t *actions=stages+(uint32_t)nStages*16u;
    uint8_t *options=actions+(uint32_t)nActions*4u;
    uint8_t *strpool=options+(uint32_t)nOpts*2u;
    SIG(0x10)=((uint32_t)nStages<<16)|nActions;
    uint16_t cur=root; int32_t cur_action=-1; uint16_t cur_opt=0; char ap[160]; uint32_t guard=0;
    for(;;){
        if(cur>=nStages) return 0;
        uint8_t *S=stages+(uint32_t)cur*16u;
        uint16_t img=leu16(S+0), aud=leu16(S+2);
        uint16_t okA=leu16(S+4), okO=leu16(S+6), hmA=leu16(S+8), hmO=leu16(S+10);
        uint8_t ctl=S[12];
        if(img!=0xFFFFu){ uint32_t w,h; asset_path(ap,uuid,(const char*)(strpool+img)); show_qoi(ap,&w,&h); }
        if(aud!=0xFFFFu){ asset_path(ap,uuid,(const char*)(strpool+aud)); au_start(ap); }
        uint32_t mask=0;
        if(ctl&1u) mask|=CTL_OK;
        if(ctl&2u) mask|=CTL_HOME;
        if(ctl&4u) mask|=CTL_WHEEL;
        if(ctl&8u) mask|=CTL_AUTO;
        uint32_t ev=wait_nav_event(mask);
        au_stop();
        SIG(0x18)=ev; SIG(0x1C)=cur;
        if(ev==EV_HOME){
            if(hmA!=0xFFFFu){ cur_action=hmA; cur_opt=hmO;
                uint8_t *A=actions+(uint32_t)hmA*4u; cur=leu16(options+(uint32_t)(leu16(A)+cur_opt)*2u); }
            else return 0;                                   /* pas de home -> sortie menu */
        } else if(ev==EV_LEFT || ev==EV_RIGHT){
            if(cur_action>=0){
                uint8_t *A=actions+(uint32_t)cur_action*4u; uint16_t st=leu16(A), no=leu16(A+2);
                if(no>0){ cur_opt=(ev==EV_RIGHT)?(uint16_t)((cur_opt+1u)%no):(uint16_t)((cur_opt+no-1u)%no);
                    cur=leu16(options+(uint32_t)(st+cur_opt)*2u); }
            }
        } else {                                             /* OK / autoplay -> transition ok */
            if(okA!=0xFFFFu){ cur_action=okA; cur_opt=okO;
                uint8_t *A=actions+(uint32_t)okA*4u; cur=leu16(options+(uint32_t)(leu16(A)+cur_opt)*2u); }
            else return 0;                                   /* fin -> retour menu */
        }
        if(++guard>500000u) return 0;
    }
}

/* lance l'entrée sel : pack STUdio si story.pack présent, sinon histoire chip32 */
static void launch_story(int sel){
    story_t *s=&g_lib[sel];
    char path[160]; int p=scat(path,0,"/"); p=scat(path,p,s->uuid); scat(path,p,"/story.pack");
    if(f_open(&g_f,path,FA_READ)==FR_OK){ f_close(&g_f); play_pack(s->uuid); return; }
    play_story(sel);
}

static void run_player(void){
    SIG(0x00)=0x0571055Fu;   /* v3 : bibliothèque + menu carrousel */
    ost_display_initialize();
    lunii_display_fill(0x0000);
    au_init();

    SIG(0x04)=(uint32_t)f_mount(&g_fs,"",1);
    if(load_library()<=0){ for(;;){ lunii_display_fill(0xF800); ost_system_delay_ms(500); } }
    SIG(0x10)=(uint32_t)g_nstories;

    int sel=0;
    for(;;){
        draw_menu(sel);
        if(g_lib[sel].sound[0]){ char sp[128]; asset_path(sp,g_lib[sel].uuid,g_lib[sel].sound); au_start(sp); }
        uint32_t ev=wait_nav_event(CTL_OK|CTL_WHEEL);
        au_stop();
        if(ev==EV_LEFT)       sel=(sel-1+g_nstories)%g_nstories;
        else if(ev==EV_RIGHT) sel=(sel+1)%g_nstories;
        else if(ev==EV_OK){ lunii_display_fill(0x0000); launch_story(sel); }
        /* EV_HOME en menu : ignoré */
    }
}

int main(void){
    ost_system_initialize();            /* horloge 16 MHz + SysTick + UART */
    if (usb_vbus_present())             /* USB branché -> drive USB (ne revient pas) */
        usb_drive_mode();
    run_player();                       /* sinon : lecteur d'histoires */
    for(;;){ }
}
