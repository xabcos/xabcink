#pragma once
// Only the isolated diagnostic build can opt into a RAM-backed FAT volume.
// There is no SD mount on this path, and the block operations never call SPI.
#include "diskio_impl.h"
namespace bench {
constexpr uint32_t sectors = 3072;
static uint8_t* disk;
static BYTE drive = FF_DRV_NOT_USED;
DSTATUS status(BYTE d) { return disk && d == drive ? 0 : STA_NOINIT; }
DRESULT readBlocks(BYTE d, BYTE* dst, uint32_t sector, unsigned n) {
    if (status(d) || sector >= sectors || n > sectors - sector)
        return RES_PARERR;
    memcpy(dst, disk + 512 * sector, 512 * n);
    return RES_OK;
}
DRESULT writeBlocks(BYTE d, const BYTE* src, uint32_t sector, unsigned n) {
    if (status(d) || sector >= sectors || n > sectors - sector)
        return RES_PARERR;
    memcpy(disk + 512 * sector, src, 512 * n);
    return RES_OK;
}
DRESULT control(BYTE d, BYTE cmd, void* arg) {
    if (status(d))
        return RES_NOTRDY;
    switch (cmd) {
    case CTRL_SYNC:
        break;
    case GET_SECTOR_SIZE:
        *static_cast<WORD*>(arg) = 512;
        break;
    case GET_SECTOR_COUNT:
        *static_cast<DWORD*>(arg) = sectors;
        break;
    case GET_BLOCK_SIZE:
        *static_cast<DWORD*>(arg) = 1;
        break;
    default:
        return RES_PARERR;
    }
    return RES_OK;
}
bool begin() {
    if (disk || ff_diskio_get_drive(&drive) != ESP_OK || drive != 0)
        return false;
    disk = static_cast<uint8_t*>(heap_caps_calloc(sectors, 512, MALLOC_CAP_SPIRAM));
    if (!disk)
        return false;
    const ff_diskio_impl_t ops{status, status, readBlocks, writeBlocks, control};
    ff_diskio_register(drive, &ops);
    static const esp_vfs_fat_conf_t conf{"/ram", "0:", 3};
    FATFS* fs = nullptr;
    static uint8_t work[4096];
    MKFS_PARM format{};
    format.fmt = FM_FAT | FM_SFD;
    return esp_vfs_fat_register_cfg(&conf, &fs) == ESP_OK &&
           f_mkfs(conf.fat_drive, &format, work, sizeof work) == FR_OK &&
           f_mount(fs, conf.fat_drive, 1) == FR_OK;
}
} // namespace bench
