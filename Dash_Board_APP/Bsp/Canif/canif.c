#include "canif.h"
#include "bsp_UART.h"

static CAN_TxHeaderTypeDef TxMessage;
static CAN_RxHeaderTypeDef RxMessage;

static void CANFilter_Config(void);
static uint32_t canif_last_recv_time = 0;

void canif_reset_timeout(void)
{
    canif_last_recv_time = HAL_GetTick();
}

uint8_t canif_is_timeout(void)
{
    if ((HAL_GetTick() - canif_last_recv_time) >= CAN_OTA_TIMEOUT_MS)
    {
        return 1;
    }
    return 0;
}

uint8_t canif_init()
{
    /* 1. CAN Filter Config（MX_CAN_Init已在main.c中调用过，不再重复） */
    CANFilter_Config();

    /* 2. ⚠️ 不使能CAN接收中断！APP使用轮询方式(Can_Handle)接收CAN数据，
          无需中断。若开启中断但缺少USB_LP_CAN1_RX0_IRQHandler，
          CPU会卡死在startup弱定义的死循环中 */
    printf("CAN uses polling mode (no interrupt)\r\n");

    /* 3. 使能CAN通道 */
    if (HAL_CAN_Start(&hcan) != HAL_OK)
    {
        printf("CAN Start Fail\r\n");
        Error_Handler();
    }
    printf("CAN Start Success\r\n");

    return 0;
}

/* CAN过滤器配置：只接收标准帧ID 0x0B3和0x0B4 */
static void CANFilter_Config(void)
{
    CAN_FilterTypeDef  sFilterConfig;

    sFilterConfig.FilterBank = 0;
    sFilterConfig.FilterMode = CAN_FILTERMODE_IDMASK;
    sFilterConfig.FilterScale = CAN_FILTERSCALE_32BIT;
    // 只接收标准帧ID 0x0B3和0x0B4
    sFilterConfig.FilterIdHigh = 0x0B3 << 5;
    sFilterConfig.FilterIdLow = 0x0000;                  // IDE=0(标准帧), RTR=0(数据帧)
    sFilterConfig.FilterMaskIdHigh = 0x7F8 << 5;         // ID高8位必须匹配
    sFilterConfig.FilterMaskIdLow = 0x0006;              // IDE和RTR必须匹配
    sFilterConfig.FilterFIFOAssignment = CAN_RX_FIFO0;
    sFilterConfig.FilterActivation = CAN_FILTER_ENABLE;
    if (HAL_CAN_ConfigFilter(&hcan, &sFilterConfig) != HAL_OK) {
        printf("CAN Filter Config Fail!\r\n");
        Error_Handler();
    }
    printf("CAN Filter Config Success!\r\n");
}

uint8_t CAN1_Send_Msg(uint32_t id, uint8_t *msg, uint8_t len)
{
    uint16_t i = 0;
    uint32_t txMailBox = CAN_TX_MAILBOX0;
    uint8_t send_buf[8];

    TxMessage.StdId = id;
    TxMessage.ExtId = id;
    TxMessage.IDE = CAN_ID_STD;
    TxMessage.RTR = CAN_RTR_DATA;
    TxMessage.DLC = len;

    for(i = 0; i < len; i++)
    send_buf[i] = msg[i];

    if(HAL_CAN_AddTxMessage(&hcan, &TxMessage, send_buf, &txMailBox) != HAL_OK)
        return 1;

    while(HAL_CAN_GetTxMailboxesFreeLevel(&hcan) != 3);

    return 0;
}

uint8_t CAN1_Recv_Msg(uint32_t *id, uint8_t *buf)
{
    if(HAL_CAN_GetRxFifoFillLevel(&hcan, CAN_RX_FIFO0) == 0)
    {
        /* ⚠️ 修复：FIFO 空必须返回 0，否则调用方 if(recv_len > 0) 会误判为"收到 1 字节"
           后果：主循环死循环 printf，把 CPU 100% 占满，UI/LVGL 全部饿死 */
        return 0;
    }

    HAL_CAN_GetRxMessage(&hcan, CAN_RX_FIFO0, &RxMessage, buf);

    if(id != 0)
    {
        // 根据IDE位判断是标准帧还是扩展帧
        if(RxMessage.IDE == CAN_ID_STD)
            *id = RxMessage.StdId;
        else
            *id = RxMessage.ExtId;
    }

    return RxMessage.DLC;
}
