#include "main.h"

#ifndef __OTA_FLASH_H__
#define __OTA_FLASH_H__

#define OTA_FLASH_OK         (0x00U)
#define OTA_FLASH_ERR_SIZE   (0x01U)
#define OTA_FLASH_ERR_WRITE  (0x02U)
#define OTA_FLASH_ERR_VERIFY (0x03U)
#define OTA_FLASH_ERR_PARAM  (0x04U)

uint8_t ota_flash_begin(uint32_t file_size);
uint8_t ota_flash_write_block(uint32_t offset, uint8_t *data, uint32_t len);
uint8_t ota_flash_end(void);
void ota_flash_reset_and_jump(void);

#endif /* __OTA_FLASH_H__ */