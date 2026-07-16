#include "canif.h"
#include "bsp_UART.h"
#include "ota_manager.h"
#include "inter_flashif.h"

// CAN_TxHeaderTypeDef can_Tx;
static CAN_TxHeaderTypeDef TxMessage; // CAN���͵���Ϣ����Ϣͷ
static CAN_RxHeaderTypeDef RxMessage; // CAN���յ���Ϣ����Ϣͷ


static void CANFilter_Config(void);
static uint32_t canif_last_recv_time = 0;

IsoTpLink g_link;

volatile uint8_t g_can_ota_triggered = 0;
volatile uint8_t g_can_ota_ack_sent = 0;

#define CAN_RX_BUF_SIZE 16
typedef struct {
    uint32_t id;
    uint8_t data[8];
    uint8_t len;
} CanRxFrame;
static CanRxFrame can_rx_buf[CAN_RX_BUF_SIZE];
static volatile uint16_t can_rx_head = 0;
static volatile uint16_t can_rx_tail = 0;

void canif_reset_timeout(void)
{
    canif_last_recv_time = HAL_GetTick();
}

/**
 * @brief CAN ��ʱ���ƣ�����ʱ�ȴ���ֱ����ת��APP��
 *
 * @return uint8_t
 * @retvl  1   -- �Ѿ���ʱ
 *         0   -- δ��ʱ
 */
uint8_t canif_is_timeout(void)
{
    if ((HAL_GetTick() - canif_last_recv_time) >= CAN_OTA_TIMEOUT_MS)
    {
        return 1;
    }
    return 0;
}
/**
 * @brief CAN �����ʼ��
 *
 * @return uint8_t
 */
uint8_t canif_init()
{
    uint32_t can_state;

    /* 1. CAN Filter Config */
    CANFilter_Config();
	
		/* 2. ���ý����ж� */
    if (HAL_CAN_ActivateNotification(&hcan, CAN_IT_RX_FIFO0_MSG_PENDING) != HAL_OK)
    {
        printf("CAN Activate Notification Fail\r\n");
        Error_Handler();
    }
    printf("CAN Activate Notification Success\r\n");

    /* 3. ʹ��CANͨ�� */
    if (HAL_CAN_Start(&hcan) != HAL_OK)
    {
        printf("CAN Start Fail\r\n");
        Error_Handler();
    }
    printf("CAN Start Success\r\n");

    can_state = HAL_CAN_GetState(&hcan);
    printf("CAN State: %lu\r\n", can_state);
    
    return 0;
}


/* CAN���������ú��� */
static void CANFilter_Config(void)
{
    CAN_FilterTypeDef  sFilterConfig;
    
    sFilterConfig.FilterBank = 0;                       //CAN��������ţ���Χ0-27
    sFilterConfig.FilterMode = CAN_FILTERMODE_IDMASK;   //CAN������ģʽ������ģʽ���б�ģʽ
    sFilterConfig.FilterScale = CAN_FILTERSCALE_32BIT;  //CAN�������߶ȣ�16λ��32λ
    sFilterConfig.FilterIdHigh = 0x000 << 5;				//32λ�£��洢Ҫ����ID�ĸ�16λ
    sFilterConfig.FilterIdLow = 0x0000;					//32λ�£��洢Ҫ����ID�ĵ�16λ
    sFilterConfig.FilterMaskIdHigh = 0x0000;			//����ģʽ�£��洢��������
    sFilterConfig.FilterMaskIdLow = 0x0000;
    sFilterConfig.FilterFIFOAssignment = CAN_RX_FIFO0;				//����ͨ����������ƥ��󣬴洢���ĸ�FIFO
    sFilterConfig.FilterActivation = CAN_FILTER_ENABLE;    		//���������
	#if 0
    sFilterConfig.SlaveStartFilterBank = 14;             ////ָ��ΪCAN1������ٸ��˲�����
  #endif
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
    uint32_t start_tick = HAL_GetTick();
	
    TxMessage.StdId = id;
    TxMessage.ExtId = id;
    TxMessage.IDE = CAN_ID_STD;
    TxMessage.RTR = CAN_RTR_DATA;
    TxMessage.DLC = len;
	
    for(i = 0; i < len; i++)
	send_buf[i] = msg[i];
	
    if(HAL_CAN_AddTxMessage(&hcan, &TxMessage, send_buf, &txMailBox) != HAL_OK)
	    return 1;	

    while(HAL_CAN_GetTxMailboxesFreeLevel(&hcan) != 3)
    {
        if (HAL_GetTick() - start_tick > 100)
        {
            printf("[CAN TX TIMEOUT] ID=0x%03X, TSR=0x%08lX, ESR=0x%08lX\r\n",
                   id, hcan.Instance->TSR, hcan.Instance->ESR);
            return 2;
        }
    }

    return 0;
}

/**
 * @brief ���ݽ��ղ�ѯ
 * 
 * @param buf ���յ����ݵĻ�����
 * @return uint8_t ���յ������ݳ���
 */
uint8_t CAN1_Recv_Msg(uint32_t *id, uint8_t *buf)
{
    uint16_t i = 0;

    if(HAL_CAN_GetRxFifoFillLevel(&hcan, CAN_RX_FIFO0) == 0)
    {
        /* ⚠️ 修复：FIFO 空必须返回 0，否则调用方 if(len > 0) 会误判为"收到 1 字节"
           后果：Bootloader 主循环死循环 printf，CPU 100% 占满，
           无法及时读 FIFO，0x0B3 OTA 触发帧即使到了也读不到，导致 30 秒超时跳转 APP */
        return 0;
    }

    HAL_CAN_GetRxMessage(&hcan, CAN_RX_FIFO0, &RxMessage, buf);

    if(id != 0)
    {
        *id = RxMessage.StdId;
    }
    
    return RxMessage.DLC;
}

static uint32_t can_debug_tick = 0;

void canif_poll_rx_debug(void)
{
    while (can_rx_head != can_rx_tail)
    {
        uint32_t can_id = can_rx_buf[can_rx_tail].id;
        uint8_t len = can_rx_buf[can_rx_tail].len;
        uint8_t *recv_buf = can_rx_buf[can_rx_tail].data;
        can_rx_tail = (can_rx_tail + 1) % CAN_RX_BUF_SIZE;
        
        printf("[CAN POLL] ID=0x%03X, Len=%d, Data:", can_id, len);
        for (uint8_t i = 0; i < len; i++)
        {
            printf("%02X ", recv_buf[i]);
        }
        printf("\r\n");
        
        if (can_id == CAN_ID_CALL_OTA)
        {
            canif_reset_timeout();
            if(recv_buf[0] == 0xBE && recv_buf[1] == 0xAD &&
               recv_buf[2] == 0xBE && recv_buf[3] == 0xEF && recv_buf[4] == 0x01)
            {
                ota_state_t ota_st = ota_manager_get_state();
                if (ota_st == OTA_STATE_IDLE)
                {
                    g_can_ota_triggered = 1;
                    ota_manager_begin(OTA_CH_CAN_ISOTP, INTER_FLASH_APP_SIZE);
                    uint8_t ack_msg[8] = {0xBE, 0xAD, 0xBE, 0xEF, 0x00, 0xAA, 0xAA, 0xAA};
                    uint8_t tx_ret = CAN1_Send_Msg(CAN_ID_CALL_OTA_ACK, ack_msg, 8);
                    if (tx_ret == 0) {
                        printf("[CAN TX OK] ACK 0x0D3 sent\r\n");
                    } else {
                        printf("[CAN TX FAIL] ACK 0x0D3 ret=%d, TSR=0x%08lX, ESR=0x%08lX\r\n",
                               tx_ret, hcan.Instance->TSR, hcan.Instance->ESR);
                    }
                    g_can_ota_ack_sent = 1;
                    printf("[OTA] 0x0B3 收到, 进入 OTA (begin)\r\n");
                }
                else
                {
                    uint8_t ack_msg[8] = {0xBE, 0xAD, 0xBE, 0xEF, 0x00, 0xAA, 0xAA, 0xAA};
                    uint8_t tx_ret = CAN1_Send_Msg(CAN_ID_CALL_OTA_ACK, ack_msg, 8);
                    if (tx_ret == 0) {
                        printf("[CAN TX OK] ACK 0x0D3 sent (repeat)\r\n");
                    } else {
                        printf("[CAN TX FAIL] ACK 0x0D3 ret=%d, TSR=0x%08lX, ESR=0x%08lX\r\n",
                               tx_ret, hcan.Instance->TSR, hcan.Instance->ESR);
                    }
                    printf("[OTA] 0x0B3 重复收到, OTA 进行中 (state=%d), 跳过 begin, 仅回 ACK\r\n", ota_st);
                }
            }
        }
        else if (can_id == CAN_ID_OTA_RECV || can_id == CAN_ID_OTA_SEND)
        {
            canif_reset_timeout();
            printf("[isotp] calling isotp_on_can_message, ID=0x%03X, len=%d, data=%02X %02X %02X %02X\r\n", 
                   can_id, len, recv_buf[0], recv_buf[1], recv_buf[2], recv_buf[3]);
            extern void isotp_on_can_message(IsoTpLink *link, uint8_t *data, uint8_t len);
            isotp_on_can_message(&g_link, recv_buf, len);
        }
    }
    
    if ((HAL_GetTick() - can_debug_tick) >= 2000)
    {
        can_debug_tick = HAL_GetTick();
        uint32_t fifo_level = HAL_CAN_GetRxFifoFillLevel(&hcan, CAN_RX_FIFO0);
        uint32_t can_state = HAL_CAN_GetState(&hcan);
        uint32_t error_code = HAL_CAN_GetError(&hcan);
        
        printf("[CAN DBG] State=%lu, FIFO=%lu, Error=%lu\r\n", can_state, fifo_level, error_code);
    }
}

void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)
{
    uint32_t can_id;
    uint8_t recv_buf[8] = {0};
    uint8_t len;
		
    len = CAN1_Recv_Msg(&can_id, recv_buf);
    if (len > 0 && len <= 8)
    {
        uint16_t next_head = (can_rx_head + 1) % CAN_RX_BUF_SIZE;
        if (next_head != can_rx_tail)
        {
            can_rx_buf[can_rx_head].id = can_id;
            can_rx_buf[can_rx_head].len = len;
            memcpy(can_rx_buf[can_rx_head].data, recv_buf, len);
            can_rx_head = next_head;
        }
    }
}
