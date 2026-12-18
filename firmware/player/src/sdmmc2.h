#ifndef SDMMC2_H
#define SDMMC2_H
#include <stdint.h>

/* Driver SDMMC2 4-bit, lecture seule (FatFS FF_FS_READONLY=1).
 * Brochage confirmé : CK=PD6 CMD=PD7 D0=PG9 D1=PG10 D2=PG11(AF10) D3=PG12 (AF11). */

typedef enum { SD_OK = 0, SD_ERR_TIMEOUT, SD_ERR_CRC, SD_ERR_RESP, SD_ERR_NOCARD } sd_status_t;

void        sd_set_core_hz(uint32_t hz);                    /* horloge noyau SDMMC (défaut 16 MHz) */
sd_status_t sd_init(void);                                  /* identifie + sélectionne la carte */
sd_status_t sd_read_block(uint32_t lba, uint8_t *buf);      /* lit 1 bloc de 512 o */
sd_status_t sd_write_block(uint32_t lba, const uint8_t *buf);/* écrit 1 bloc de 512 o (CMD24) */
uint32_t    sd_block_count(void);                           /* nb de blocs (0 si inconnu) */
int         sd_is_ready(void);

#endif
