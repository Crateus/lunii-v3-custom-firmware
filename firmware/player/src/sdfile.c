/* sdfile — test écriture FICHIER via FatFS R/W (disk_write -> sd_write_block / CMD24).
 * SÛR : FatFS n'alloue que des clusters libres ; crée /wtest.txt, écrit 2 Ko, referme,
 * relit, vérifie octet par octet, puis SUPPRIME le fichier (carte laissée propre).
 *
 * Signature @0x2003FF00 :
 *   FF00 magic 0x05F11E01
 *   FF04 f_mount          FF08 f_open(write)   FF0C f_write
 *   FF10 octets écrits    FF14 f_close         FF18 f_open(read)
 *   FF1C f_read           FF20 octets relus    FF24 vérif (0=ok, sinon idx+1)
 *   FF28 f_unlink         FF2C taille fichier  FF30 CODE GLOBAL (0=SUCCÈS)
 *   FF90 vivant
 */
#include "stm32f730.h"
#include "ost_hal.h"
#include "ff.h"

#define SIG(off) REG32(0x2003FF00u + (off))
extern void lunii_display_fill(uint16_t color);

#define N 2048u
static FATFS g_fs; static FIL g_f;
static uint8_t wbuf[N], rbuf[N];

int main(void){
    ost_system_initialize();
    SIG(0x00)=0x05F11E01u;
    SIG(0x30)=0xFFFFFFFFu;
    ost_display_initialize();
    lunii_display_fill(0x001F);                    /* bleu = en cours */

    FRESULT fr; UINT bw=0, br=0;

    SIG(0x04)=(fr=f_mount(&g_fs,"",1));
    if(fr!=FR_OK){ SIG(0x30)=1; goto done; }

    for(uint32_t i=0;i<N;i++) wbuf[i]=(uint8_t)((i*131u + 7u) & 0xFF);

    SIG(0x08)=(fr=f_open(&g_f,"/wtest.txt",FA_CREATE_ALWAYS|FA_WRITE));
    if(fr!=FR_OK){ SIG(0x30)=2; goto done; }
    SIG(0x0C)=(fr=f_write(&g_f,wbuf,N,&bw));  SIG(0x10)=bw;
    if(fr!=FR_OK || bw!=N){ f_close(&g_f); SIG(0x30)=3; goto done; }
    SIG(0x14)=(fr=f_close(&g_f));
    if(fr!=FR_OK){ SIG(0x30)=4; goto done; }

    SIG(0x18)=(fr=f_open(&g_f,"/wtest.txt",FA_READ));
    if(fr!=FR_OK){ SIG(0x30)=5; goto done; }
    SIG(0x2C)=(uint32_t)f_size(&g_f);
    SIG(0x1C)=(fr=f_read(&g_f,rbuf,N,&br));  SIG(0x20)=br;
    f_close(&g_f);
    if(fr!=FR_OK || br!=N){ SIG(0x30)=6; goto done; }

    uint32_t bad=0;
    for(uint32_t i=0;i<N;i++){ if(rbuf[i]!=wbuf[i]){ bad=i+1u; break; } }
    SIG(0x24)=bad;
    if(bad!=0){ SIG(0x30)=7; goto done; }

    SIG(0x28)=(fr=f_unlink("/wtest.txt"));         /* nettoyage */
    if(fr!=FR_OK){ SIG(0x30)=8; goto done; }

    SIG(0x30)=0;                                   /* SUCCÈS total */
    lunii_display_fill(0x07E0);                    /* vert */
done:
    if(SIG(0x30)!=0) lunii_display_fill(0xF800);   /* rouge = échec */
    for(uint32_t n=0;;n++){ SIG(0x90)=n; ost_system_delay_ms(500); }
}
