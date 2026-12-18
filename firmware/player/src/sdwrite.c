/* sdwrite — test MATÉRIEL de l'écriture SD (sd_write_block / CMD24), SANS FatFS.
 *
 * SÛR POUR LA CARTE : écrit uniquement dans le GAP RÉSERVÉ entre la MBR (LBA0) et
 * le début de la 1re partition (hors système de fichiers), avec sauvegarde du
 * contenu d'origine PUIS restauration à l'identique. Vérifie :
 *   (a) le motif de test est bien relu, (b) l'original est bien restauré.
 *
 * Signature @0x2003FF00 :
 *   FF00 magic 0x05DEED01
 *   FF04 sd_init status (0=ok)
 *   FF08 nb blocs carte
 *   FF0C MBR[510..511] (0xAA55 attendu, little-endian -> 0x0000AA55)
 *   FF10 LBA début partition 1 (table MBR @0x1BE+8)
 *   FF14 LBA scratch utilisé (= part_start-1)
 *   FF18 status écriture motif (0=ok)
 *   FF1C relecture motif : 0 = conforme, sinon index du 1er octet faux +1
 *   FF20 status restauration (0=ok)
 *   FF24 relecture après restauration : 0 = original rétabli
 *   FF28 mot de contrôle relu (doit valoir 0x5A5AA5A5)
 *   FF2C code global (0=SUCCÈS total, sinon étape qui a échoué)
 *   FF90 compteur "vivant"
 */
#include "stm32f730.h"
#include "ost_hal.h"
#include "sdmmc2.h"

#define SIG(off) REG32(0x2003FF00u + (off))
extern void lunii_display_fill(uint16_t color);

static uint8_t mbr[512], orig[512], test[512], back[512];

static uint32_t leu32(const uint8_t *p){
    return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}

int main(void){
    ost_system_initialize();
    SIG(0x00)=0x05DEED01u;
    SIG(0x2C)=0xFFFFFFFFu;            /* code global = en cours */
    ost_display_initialize();
    lunii_display_fill(0x001F);       /* bleu = en cours */

    sd_status_t st = sd_init();
    SIG(0x04)=(uint32_t)st;
    if(st!=SD_OK){ SIG(0x2C)=1; goto done; }
    SIG(0x08)=sd_block_count();

    /* lire la MBR */
    if(sd_read_block(0, mbr)!=SD_OK){ SIG(0x2C)=2; goto done; }
    SIG(0x0C)=(uint32_t)(mbr[510] | (mbr[511]<<8));
    uint32_t part_start = leu32(&mbr[0x1C6]);     /* LBA début partition 1 (0x1BE + 8) */
    SIG(0x10)=part_start;
    if((mbr[510]|(mbr[511]<<8))!=0xAA55){ SIG(0x2C)=3; goto done; }
    /* bornes de sûreté : gap présent, valeur plausible (<512 Mo), dans la carte */
    if(part_start<2u || part_start>0x100000u ||
       (sd_block_count()!=0 && part_start>=sd_block_count())){ SIG(0x2C)=4; goto done; }

    uint32_t scratch = part_start - 1u;           /* secteur du gap réservé */
    SIG(0x14)=scratch;

    /* 1) sauvegarder l'original du secteur scratch */
    if(sd_read_block(scratch, orig)!=SD_OK){ SIG(0x2C)=5; goto done; }

    /* 2) préparer un motif de test déterministe */
    for(int i=0;i<512;i++) test[i]=(uint8_t)((i*7 + 0xA5) & 0xFF);
    test[0]=0xA5; test[1]=0xA5; test[2]=0x5A; test[3]=0x5A;   /* -> 0x5A5AA5A5 LE */

    /* 3) écrire le motif, relire, vérifier */
    SIG(0x18)=(uint32_t)sd_write_block(scratch, test);
    if(SIG(0x18)!=0){ SIG(0x2C)=6; goto done; }
    if(sd_read_block(scratch, back)!=SD_OK){ SIG(0x2C)=7; goto done; }
    SIG(0x28)=leu32(&back[0]);
    uint32_t bad=0;
    for(int i=0;i<512;i++){ if(back[i]!=test[i]){ bad=(uint32_t)i+1u; break; } }
    SIG(0x1C)=bad;
    if(bad!=0){ SIG(0x2C)=8; goto done; }

    /* 4) restaurer l'original, re-vérifier */
    SIG(0x20)=(uint32_t)sd_write_block(scratch, orig);
    if(SIG(0x20)!=0){ SIG(0x2C)=9; goto done; }
    if(sd_read_block(scratch, back)!=SD_OK){ SIG(0x2C)=10; goto done; }
    uint32_t bad2=0;
    for(int i=0;i<512;i++){ if(back[i]!=orig[i]){ bad2=(uint32_t)i+1u; break; } }
    SIG(0x24)=bad2;
    if(bad2!=0){ SIG(0x2C)=11; goto done; }

    SIG(0x2C)=0;                      /* SUCCÈS total */
    lunii_display_fill(0x07E0);       /* vert */
done:
    if(SIG(0x2C)!=0) lunii_display_fill(0xF800);  /* rouge = échec */
    for(uint32_t n=0;;n++){ SIG(0x90)=n; ost_system_delay_ms(500); }
}
