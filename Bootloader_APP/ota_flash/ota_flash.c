#include "ota_flash.h"
#include "inter_flashif.h"
#include "inter_flash_cfg.h"
#include <string.h>

static uint32_t g_ota_total_size = 0;
static uint32_t g_ota_written_size = 0;
static uint8_t g_write_buf[FLASH_PAGE_SIZE] = {0};
static uint32_t g_write_buf_len = 0;
static uint32_t g_current_page = 0;

uint8_t ota_flash_begin(uint32_t file_size)
{
    if (file_size > INTER_FLASH_APP_SIZE)
    {
        printf("[OTA] file size %d exceeds APP area %d\r\n", 
               file_size, INTER_FLASH_APP_SIZE);
        return OTA_FLASH_ERR_SIZE;
    }

    g_ota_total_size = file_size;
    g_ota_written_size = 0;
    g_write_buf_len = 0;
    g_current_page = 0;

    printf("[OTA] ota_flash_begin, size=%d\r\n", file_size);

    if (inter_flash_cfg_set_app_update_flag(OTA_FLAG_UPGRADING) != 0)
    {
        printf("[OTA] set upgrading flag failed\r\n");
        return OTA_FLASH_ERR_PARAM;
    }

    for (uint32_t addr = INTER_FLASH_APP_ADDR; 
         addr < INTER_FLASH_APP_ADDR + file_size; 
         addr += FLASH_PAGE_SIZE)
    {
        inter_flashif_erase_page(addr);
    }

    printf("[OTA] APP area erased\r\n");
    return OTA_FLASH_OK;
}

uint8_t ota_flash_write_block(uint32_t offset, uint8_t *data, uint32_t len)
{
    if (offset + len > g_ota_total_size)
    {
        printf("[OTA] write out of range\r\n");
        return OTA_FLASH_ERR_SIZE;
    }

    uint32_t page_addr = INTER_FLASH_APP_ADDR + (offset / FLASH_PAGE_SIZE) * FLASH_PAGE_SIZE;
    uint32_t page_offset = offset % FLASH_PAGE_SIZE;

    if (page_offset + len <= FLASH_PAGE_SIZE)
    {
        memcpy(&g_write_buf[page_offset], data, len);
        g_write_buf_len = (page_offset + len) > g_write_buf_len ? (page_offset + len) : g_write_buf_len;

        if (g_write_buf_len == FLASH_PAGE_SIZE)
        {
            inter_flashif_write_page(page_addr, (uint32_t *)g_write_buf, FLASH_PAGE_SIZE / 4);
            g_write_buf_len = 0;
            memset(g_write_buf, 0, FLASH_PAGE_SIZE);
        }
    }
    else
    {
        uint32_t first_part = FLASH_PAGE_SIZE - page_offset;
        memcpy(&g_write_buf[page_offset], data, first_part);
        inter_flashif_write_page(page_addr, (uint32_t *)g_write_buf, FLASH_PAGE_SIZE / 4);

        uint32_t remaining = len - first_part;
        uint32_t second_page = page_addr + FLASH_PAGE_SIZE;
        
        memset(g_write_buf, 0, FLASH_PAGE_SIZE);
        memcpy(g_write_buf, &data[first_part], remaining);
        g_write_buf_len = remaining;

        if (remaining == FLASH_PAGE_SIZE)
        {
            inter_flashif_write_page(second_page, (uint32_t *)g_write_buf, FLASH_PAGE_SIZE / 4);
            g_write_buf_len = 0;
            memset(g_write_buf, 0, FLASH_PAGE_SIZE);
        }
    }

    g_ota_written_size += len;
    return OTA_FLASH_OK;
}

uint8_t ota_flash_end(void)
{
    if (g_write_buf_len > 0)
    {
        uint32_t page_addr = INTER_FLASH_APP_ADDR + ((g_ota_written_size - 1) / FLASH_PAGE_SIZE) * FLASH_PAGE_SIZE;

        if (g_write_buf_len % 2 != 0)
        {
            g_write_buf[g_write_buf_len] = 0xFF;
            g_write_buf_len++;
        }

        uint32_t word_count = (g_write_buf_len + 3) / 4;
        inter_flashif_write_page(page_addr, (uint32_t *)g_write_buf, word_count);
    }

    printf("[OTA] verifying...\r\n");

    uint8_t verify_buf[FLASH_PAGE_SIZE] = {0};
    for (uint32_t offset = 0; offset < g_ota_total_size; offset += FLASH_PAGE_SIZE)
    {
        uint32_t read_size = (g_ota_total_size - offset) > FLASH_PAGE_SIZE ? FLASH_PAGE_SIZE : (g_ota_total_size - offset);
        inter_flashif_read_page(INTER_FLASH_APP_ADDR + offset, verify_buf, read_size);

        if (offset == 0)
        {
            if ((verify_buf[0] != 0x20) || ((verify_buf[1] & 0xFF) != 0x00) || 
                (verify_buf[2] != 0x00) || (verify_buf[3] != 0x00))
            {
                printf("[OTA] stack top invalid at offset %d\r\n", offset);
                return OTA_FLASH_ERR_VERIFY;
            }
        }
    }

    printf("[OTA] verify passed\r\n");

    if (inter_flash_cfg_set_app_update_flag(OTA_FLAG_VALID) != 0)
    {
        printf("[OTA] set valid flag failed\r\n");
        return OTA_FLASH_ERR_PARAM;
    }

    printf("[OTA] ota_flash_end completed\r\n");
    return OTA_FLASH_OK;
}

void ota_flash_reset_and_jump(void)
{
    printf("[OTA] resetting system...\r\n");
    HAL_Delay(100);
    NVIC_SystemReset();
}