#include "main.h"

#ifndef __INTER_FLASH_H__
#define __INTER_FLASH_H__

#define OTA_FLAG_VALID       (0x01U)    // APP有效，可跳转
#define OTA_FLAG_UPGRADING   (0x02U)    // 正在升级中
#define OTA_FLAG_INVALID     (0x00U)    // APP无效，不可跳转

#pragma pack(1)
typedef struct {
    uint8_t magic[4];                   // magic number 0xAABBCCDD
    uint32_t ota_bin_version;           // 待升级文件版本
    uint8_t ota_flag;                   // 升级标志
    uint8_t checksum;                   // 校验和
    uint8_t format[2];                  // 占位

}inter_flash_cfg_param_typeDef;


#pragma pack()


uint8_t inter_flash_cfg_init(void);
int8_t inter_flash_cfg_get_app_update_flag(void);
uint8_t inter_flash_cfg_set_app_update_flag(uint8_t flag);


#endif /* __INTER_FLASH_H__ */
