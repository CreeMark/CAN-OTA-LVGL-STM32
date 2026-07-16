/**
 * @file iso_tp_cfg.c
 * @author argonSong
 * @brief ��׼tp�������ļ� ʹ��can ������Ϊ500kbps
 * @version 0.1
 * @date 2024-10-30
 *
 * @copyright Copyright (c) 2024
 *
 */

#include "iso_tp_cfg.h"
#include "isotp.h"
#include "canif.h"
#include "inter_flashif.h"
#include "bsp_W25Q128.h"
#include "ota_manager.h"

#define CAN_MSG_DATA_HEAD (0xAF)
#define ISOTP_BUFSIZE 4096

static uint8_t g_isotpRecvBuf[ISOTP_BUFSIZE];
static uint8_t g_isotpSendBuf[ISOTP_BUFSIZE];

static uint8_t payload[4096] = {0};
static uint16_t payload_size = 4096;

typedef struct
{
    uint8_t fresh_flag;
    uint32_t val;
} tp_ui_val_Typedef;

tp_ui_val_Typedef tp_ui_rpm;
tp_ui_val_Typedef tp_ui_water_temp;
tp_ui_val_Typedef tp_ui_safety_belt;
tp_ui_val_Typedef tp_ui_light_color;
tp_ui_val_Typedef tp_ui_turn_light;

tp_ui_val_Typedef tp_ui_date; // ui����ʾ����
tp_ui_val_Typedef tp_ui_time; // ui����ʾʱ��

typedef enum
{
    E_DASHBOARD_DATA_TYPE_RPM = 0x01,         // �Ǳ�������
    E_DASHBOARD_DATA_TYPE_WATER_TEMP = 0x02,  // ˮ��
    E_DASHBOARD_DATA_TYPE_SAFETY_BELT = 0x03, // ��ȫ��״̬
    E_DASHBOARD_DATA_TYPE_LIGHT_COLOR = 0x04, // �ƹ���ɫ
    E_DASHBOARD_DATA_TYPE_TURN_LIGHT = 0x05,  // ת���״̬
    E_DASHBOARD_DATA_TYPE_DATE = 0x06,        // ����
    E_DASHBOARD_DATA_TYPE_TIME = 0x07,        // ʱ��
} E_DashBoard_Data_Type;

/**
 * @brief TP���ʼ��
 *
 * @return uint8_t
 */
uint8_t iso_tp_init()
{
    isotp_init_link(&g_link, CAN_ID_OTA_RECV,
                    g_isotpSendBuf, sizeof(g_isotpSendBuf),
                    g_isotpRecvBuf, sizeof(g_isotpRecvBuf));

    return 0;
}

/**
 * @brief ota �������ݰ����ͺ���
 *
 * @param pack_offset ���ݰ� д��flash ��ַƫ��
 * @param data ��������
 * @param pack_size ���ݳ���
 */
void iso_tp_send_ota_data(uint32_t pack_offset, uint8_t *data, uint32_t pack_size)
{
    uint32_t send_size = 0;
    /*
    TP: |1�ֽ� | 4�ֽ� |  4�ֽ�  | n�ֽ�����|
        |0xAF |��ַƫ��| ���ݳ��� | �������� |
    */
    payload[0] = 0xAF;
    payload[1] = (pack_offset >> 24) & 0xFF;
    payload[2] = (pack_offset >> 16) & 0xFF;
    payload[3] = (pack_offset >> 8) & 0xFF;
    payload[4] = (pack_offset >> 0) & 0xFF;
    payload[5] = (pack_size >> 24) & 0xFF;
    payload[6] = (pack_size >> 16) & 0xFF;
    payload[7] = (pack_size >> 8) & 0xFF;
    payload[8] = (pack_size >> 0) & 0xFF;
    memcpy(payload+9, data, pack_size);

    send_size = pack_size + 9; // ����ͷ�����ݰ�����

    // send_size = 16;
    int ret = isotp_blocking_send(&g_link, payload, send_size, 0xFFFFFF); // �������ݰ�
    // int ret = isotp_send(&g_link, payload, send_size);
    printf("send daat ret:%d\r\n", ret);
    isotp_poll(&g_link); // tp�����server
}

void iso_tp_send_test()
{
    uint8_t txdata[128] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
                           0x09, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
                           0x18, 0x19, 0x20};
    for (uint8_t i = 0; i < 128; i++)
    {

        txdata[i] = i;
    }

    // int  ret = isotp_send(&g_link, txdata, sizeof(txdata));
    int ret = isotp_blocking_send(&g_link, txdata, sizeof(txdata), 0xffffff);
    if (ISOTP_RET_OK == ret)
    {
        /* Send ok */
        printf("isotp_send\r\n");
    }
    else
    {
        printf("send recv error\r\n");
    }
}

void iso_tp_test()
{
    uint8_t payload[32] = {0};
    static uint32_t cnt = 0;
    for (uint32_t i = 0; i < 16; i++)
    {
        payload[i] = i;
    }
    int send_size = 32;
    // int ret = isotp_blocking_send(&g_link, payload, send_size, 0xFFFFFF); // �������ݰ�

    // isotp_poll(&g_link); // tp�����server

    cnt++;
    if (cnt == 1000)
    {
        cnt = 0;
        int ret = isotp_send(&g_link, payload, send_size);
        printf("send daat ret:%d\r\n", ret);
    }

    HAL_Delay(1);
}

static uint8_t ota_recv_data[2048] = {0};

#define OTA_WRITE_BUF_SIZE 8
typedef struct {
    uint32_t offset;
    uint8_t data[2048];
    uint32_t len;
} OtaWriteBuf;
static OtaWriteBuf ota_write_buf[OTA_WRITE_BUF_SIZE];
static volatile uint8_t ota_write_head = 0;
static volatile uint8_t ota_write_tail = 0;

void iso_tp_server(void)
{
    isotp_poll(&g_link);
    uint16_t out_size = 0;
    int ret = isotp_receive(&g_link, payload, payload_size, &out_size);
    if (ISOTP_RET_OK == ret)
    {
        printf("\r\n");
        if(payload[0] == 0xBF)
        {
            uint32_t pack_offset = ((uint32_t)payload[1] << 24) | ((uint32_t)payload[2] << 16) | ((uint32_t)payload[3] << 8) | ((uint32_t)payload[4] << 0);
            uint32_t pack_size = ((uint32_t)payload[5] << 24) | ((uint32_t)payload[6] << 16) | ((uint32_t)payload[7] << 8) | ((uint32_t)payload[8] << 0);

            uint8_t next_head = (ota_write_head + 1) % OTA_WRITE_BUF_SIZE;
            if (next_head != ota_write_tail)
            {
                ota_write_buf[ota_write_head].offset = pack_offset;
                ota_write_buf[ota_write_head].len = pack_size;
                memcpy(ota_write_buf[ota_write_head].data, &payload[9], pack_size);
                ota_write_head = next_head;
                printf("\r\npack_offset:%d, pack_size:%d (queued)\r\n", pack_offset, pack_size);
            }
            else
            {
                printf("[OTA] write buffer full, dropping packet\r\n");
            }
        }
        else if(payload[0] == 0xBE && payload[1] == 0xAD && payload[2] == 0xBE && payload[3] == 0xEF)
        {
            if (payload[4] == 0x01)
            {
                printf("[tp server] ota start...\r\n");
                ota_manager_begin(OTA_CH_CAN_ISOTP, INTER_FLASH_APP_SIZE);
                
                uint8_t ack_msg[8] = {0xBE, 0xAD, 0xBE, 0xEF, 0x00, 0xAA, 0xAA, 0xAA};
                CAN1_Send_Msg(CAN_ID_CALL_OTA_ACK, ack_msg, 8);
                printf("[tp server] OTA ack sent via CAN (ID=0x0D3)\r\n");
            }
            else if (payload[4] == 0x02)
            {
                uint32_t total_size = ((uint32_t)payload[5] << 24) | 
                                      ((uint32_t)payload[6] << 16) | 
                                      ((uint32_t)payload[7] << 8)  | 
                                      ((uint32_t)payload[8] << 0);
                
                printf("[tp server] ota end, total_size=%d\r\n", total_size);
                
                ota_manager_end(total_size);
            }
        }
    }
}

void iso_tp_process_write_queue(void)
{
    if (ota_write_head != ota_write_tail)
    {
        uint32_t offset = ota_write_buf[ota_write_tail].offset;
        uint32_t len = ota_write_buf[ota_write_tail].len;
        uint8_t *data = ota_write_buf[ota_write_tail].data;
        
        ota_write_tail = (ota_write_tail + 1) % OTA_WRITE_BUF_SIZE;
        
        ota_manager_write_to_w25q128(offset, data, len);
    }
}

// https://blog.csdn.net/kian9one/article/details/140085589#:~:text=CAN%20Transp
// ��֡����:
//  04 11 22 33 44 55 55 55

// ��֡���ԣ� 2E F1 90 01 02 03 01 02 03 04 05 06 07 08 09 10 11 12 13 14
//  ��֡��(LEN:20)
//  10 14 2E F1 90 01 02 03

// ����֡:(20+1)
// 21 01 02 03 04 05 06 07
// ����֡:(20+2)
// 22 08 09 10 11 12 13 14

// �����7x15 + 6 = 111
