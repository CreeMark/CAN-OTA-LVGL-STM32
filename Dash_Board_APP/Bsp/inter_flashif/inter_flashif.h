#include "main.h"

#ifndef __INTER_FLASHIF_H__
#define __INTER_FLASHIF_H__

/***********************************
 * flash [0x08000000 - 0x0807FFFF] *
 *                                 *
 ***********************************
 *|bootloader	 |		32k   |       |*
 *|param			 |    4k    |       |*
 *|APP				 |		220K  |       |*
 ***********************************/

#define INTER_FLASH_BOOT_LOADER     (0x08000000U)						 //Bootloader APP起始地址
#define INTER_FLASH_PARAM_ADDR      (0x0803F000U)            //参数存储区起始地址
#define INTER_FLASH_APP_ADDR        (0x08008000U)            //APP程序起始地址


void inter_flash_test(void);
uint8_t inter_flashif_smart_write_page(uint32_t addr, uint32_t *buf, uint32_t len);
uint8_t inter_flashif_write_page(uint32_t addr, uint32_t *buf, uint32_t len);
uint8_t inter_flashif_read_page(uint32_t addr, uint8_t *buf, uint32_t len);
uint8_t inter_flashif_erase_page(uint32_t addr);
uint8_t inter_flash_checksum(uint8_t *data, uint32_t len);

#endif /* __INTER_FLASHIF_H__ */
