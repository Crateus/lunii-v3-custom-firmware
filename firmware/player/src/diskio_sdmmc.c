/* Pont FatFS <-> driver SDMMC2 (lecture seule). Remplace le diskio SPI d'OST. */
#include "ff.h"
#include "diskio.h"
#include "sdmmc2.h"

DSTATUS disk_initialize(BYTE pdrv)
{
    if (pdrv) return STA_NOINIT;
    return (sd_init() == SD_OK) ? 0 : STA_NOINIT;
}

DSTATUS disk_status(BYTE pdrv)
{
    if (pdrv) return STA_NOINIT;
    return sd_is_ready() ? 0 : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    if (pdrv) return RES_PARERR;
    for (UINT i = 0; i < count; i++) {
        if (sd_read_block((uint32_t)sector + i, buff + 512u * i) != SD_OK)
            return RES_ERROR;
    }
    return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    if (pdrv) return RES_PARERR;
    for (UINT i = 0; i < count; i++) {
        if (sd_write_block((uint32_t)sector + i, buff + 512u * i) != SD_OK)
            return RES_ERROR;
    }
    return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    if (pdrv) return RES_PARERR;
    switch (cmd) {
    case CTRL_SYNC:        return RES_OK;
    case GET_SECTOR_COUNT: *(LBA_t *)buff = (LBA_t)sd_block_count(); return RES_OK;
    case GET_SECTOR_SIZE:  *(WORD *)buff  = 512; return RES_OK;
    case GET_BLOCK_SIZE:   *(DWORD *)buff = 1;   return RES_OK;
    default:               return RES_PARERR;
    }
}
