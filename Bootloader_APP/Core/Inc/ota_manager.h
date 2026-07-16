#include "main.h"

#ifndef __OTA_MANAGER_H__
#define __OTA_MANAGER_H__

typedef enum {
    OTA_STATE_IDLE = 0,
    OTA_STATE_ERASING,
    OTA_STATE_RECEIVING,
    OTA_STATE_VERIFYING,
    OTA_STATE_COPYING,
    OTA_STATE_DONE,
    OTA_STATE_ERROR,
} ota_state_t;

typedef enum {
    OTA_CH_NONE = 0,
    OTA_CH_CAN_ISOTP,
    OTA_CH_UART_YMODEM,
} ota_channel_t;

typedef enum {
    OTA_ERR_NONE = 0,
    OTA_ERR_SIZE_EXCEED,
    OTA_ERR_FLASH_ERASE,
    OTA_ERR_FLASH_WRITE,
    OTA_ERR_VERIFY,
    OTA_ERR_W25Q128_WRITE,
    OTA_ERR_W25Q128_VERIFY,
    OTA_ERR_CRC_MISMATCH,
    OTA_ERR_PARAM,
} ota_error_t;

#define OTA_MANAGER_OK      (0x00U)
#define OTA_MANAGER_ERR     (0x01U)

uint8_t ota_manager_begin(ota_channel_t ch, uint32_t firmware_size);
uint8_t ota_manager_write_data(uint32_t offset, uint8_t *data, uint32_t len);
uint8_t ota_manager_write_to_w25q128(uint32_t offset, uint8_t *data, uint32_t len);
uint8_t ota_manager_end(uint32_t firmware_size);
uint8_t ota_manager_verify_crc32(uint32_t expected_crc);
uint32_t ota_manager_calc_crc32(uint32_t addr, uint32_t size, uint8_t is_w25q128);
ota_state_t ota_manager_get_state(void);
ota_error_t ota_manager_get_error(void);
ota_channel_t ota_manager_get_channel(void);
void ota_manager_abort(void);

#endif /* __OTA_MANAGER_H__ */
