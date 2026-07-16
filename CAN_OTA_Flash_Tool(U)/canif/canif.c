#include "canif.h"
#include <stdio.h>
// CAN_TxHeaderTypeDef can_Tx;
static CAN_TxHeaderTypeDef TxMessage; // CAN���͵���Ϣ����Ϣͷ
static CAN_RxHeaderTypeDef RxMessage; // CAN���յ���Ϣ����Ϣͷ


static void CANFilter_Config(void);

/**
 * @brief CAN �����ʼ��
 *
 * @return uint8_t
 */
uint8_t canif_init()
{
    CANFilter_Config();
	
    if (HAL_CAN_ActivateNotification(&hcan, CAN_IT_RX_FIFO0_MSG_PENDING) != HAL_OK)
    {
        printf("CAN Activate Notification Fail\r\n");
        Error_Handler();
    }
    printf("CAN Activate Notification Success\r\n");

    if (HAL_CAN_Start(&hcan) != HAL_OK)
    {
        printf("CAN Start Fail\r\n");
        Error_Handler();
    }
    printf("CAN Start Success\r\n");

    // ⚠️ 新增: 启动后立即打印 CAN 控制器 ErrorCode 和 TSR 寄存器
    // 用来判断 CAN 控制器初始状态是否正常
    // TSR 寄存器: TME0/1/2 = 邮箱0/1/2 空, TERR0/1/2 = 发送错误计数超限
    printf("[CAN DIAG] Init done, ErrorCode=0x%08lX, TSR=0x%08lX, ESR=0x%08lX\r\n",
           hcan.ErrorCode, hcan.Instance->TSR, hcan.Instance->ESR);

    return 0;
}


/* CAN���������ú��� */
static void CANFilter_Config(void)
{
    CAN_FilterTypeDef  sFilterConfig;
    
    sFilterConfig.FilterBank = 0;                       //CAN��������ţ���Χ0-27
    sFilterConfig.FilterMode = CAN_FILTERMODE_IDMASK;   //CAN������ģʽ������ģʽ���б�ģʽ
    sFilterConfig.FilterScale = CAN_FILTERSCALE_32BIT;  //CAN�������߶ȣ�16λ��32λ
    sFilterConfig.FilterIdHigh = 0x000 << 5;			//32λ�£��洢Ҫ����ID�ĸ�16λ
    sFilterConfig.FilterIdLow = 0x0000;					//32λ�£��洢Ҫ����ID�ĵ�16λ
    sFilterConfig.FilterMaskIdHigh = 0x0000;			//����ģʽ�£��洢��������
    sFilterConfig.FilterMaskIdLow = 0x0000;
    sFilterConfig.FilterFIFOAssignment = CAN_RX_FIFO0;				//����ͨ����������ƥ��󣬴洢���ĸ�FIFO
    sFilterConfig.FilterActivation = CAN_FILTER_ENABLE;    		//���������
    sFilterConfig.SlaveStartFilterBank = 14;             ////ָ��ΪCAN1������ٸ��˲�����
    
    if (HAL_CAN_ConfigFilter(&hcan, &sFilterConfig) != HAL_OK) {
        printf("CAN Filter Config Fail!\r\n");
        Error_Handler();
    }
    printf("CAN Filter Config Success!\r\n");

}

// ⚠️ 修改: CAN1_Send_Msg 返回值改为详细错误码
// 0=成功, 1=AddTxMessage失败, 2=发送超时(可能总线错误/未连上)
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
    {
        // ⚠️ 入队失败,打印 ErrorCode 帮诊断
        printf("[CAN TX FAIL] ID=0x%03X, AddTxMessage Err, hcan.ErrorCode=0x%08lX\r\n",
               id, hcan.ErrorCode);
        return 1;
    }

    // ⚠️ 修改: 加 100ms 超时保护,避免总线断开时主循环卡死
    while(HAL_CAN_GetTxMailboxesFreeLevel(&hcan) != 3)
    {
        if (HAL_GetTick() - start_tick > 100)  // 100ms 超时
        {
            printf("[CAN TX TIMEOUT] ID=0x%03X, TSR=0x%08lX, ESR=0x%08lX, ErrCode=0x%08lX\r\n",
                   id, hcan.Instance->TSR, hcan.Instance->ESR, hcan.ErrorCode);
            return 2;
        }
    }

    printf("[CAN TX OK] ID=0x%03X, DLC=%d\r\n", id, len);
    return 0;
}

/**
 * @brief ���ݽ��ղ�ѯ
 * 
 * @param buf ���յ����ݵĻ�����
 * @return uint8_t ���յ������ݳ���
 */
/**
 * @brief ⚠️ CAN错误状态诊断与Bus-Off恢复
 *
 * STM32F1 ESR寄存器布局（来自HAL头文件 stm32f103xb.h）：
 *   bit 0: EWGF (Error Warning Flag)   — TEC或REC ≥ 96
 *   bit 1: EPVF (Error Passive Flag)   — TEC或REC ≥ 128
 *   bit 2: BOFF  (Bus-Off Flag)        — TEC ≥ 256
 *   bits 4:6: LEC[2:0] (Last Error Code)
 *     0=无错误, 1=Stuff Error, 2=Form Error, 3=Bit1 Error,
 *     4=Bit0 Error, 5=CRC Error, 6=软错误
 *   bits 16:23: TEC (发送错误计数器)
 *   bits 24:31: REC (接收错误计数器)
 *
 * 应在主循环中周期调用（建议每2秒）。
 * @return 0=正常, 1=检测到Bus-Off并已尝试恢复
 */
uint8_t canif_check_busoff_recovery(void)
{
    uint32_t esr = hcan.Instance->ESR;
    uint32_t tec = (esr >> 16) & 0xFF;
    uint32_t rec = (esr >> 24) & 0xFF;
    uint32_t lec = (esr >> 4) & 0x07;
    uint8_t is_busoff = (esr & CAN_ESR_BOFF) ? 1 : 0;  // ⚠️ bit 2 = BOFF
    uint8_t is_epv    = (esr & CAN_ESR_EPVF) ? 1 : 0;  // bit 1 = Error Passive
    uint8_t is_ewg    = (esr & CAN_ESR_EWGF) ? 1 : 0;  // bit 0 = Error Warning

    // ⚠️ 阶段2删除: 周期 [CAN DIAG] 打印 (正式版不需要每 2s 刷 ESR)
    // 排查问题时可临时打开, 或在 [CAN BUSOFF] 触发时查看 (已在 BUSOFF 块内打印)

    // ⚠️ 真正的Bus-Off恢复 (TEC≥256导致，BOFF=bit2=1)
    if (is_busoff)
    {
        printf("[CAN BUSOFF] 正在通过RCC复位恢复...\r\n");

        HAL_CAN_Stop(&hcan);

        // ⚠️ 通过RCC复位CAN外设，这是唯一能清除TEC/REC/ESR的方法
        __HAL_RCC_CAN1_FORCE_RESET();
        HAL_Delay(1);
        __HAL_RCC_CAN1_RELEASE_RESET();

        // 重新初始化CAN（配置波特率、模式等）
        MX_CAN_Init();

        // 重新配置过滤器和启动
        CANFilter_Config();
        HAL_CAN_ActivateNotification(&hcan, CAN_IT_RX_FIFO0_MSG_PENDING);
        HAL_CAN_Start(&hcan);

        printf("[CAN BUSOFF] 恢复完成, 新ESR=0x%08lX\r\n", hcan.Instance->ESR);
        return 1;
    }

    return 0;
}

uint8_t CAN1_Recv_Msg(uint32_t *id, uint8_t *buf)
{
    uint16_t i = 0;

    if(HAL_CAN_GetRxFifoFillLevel(&hcan, CAN_RX_FIFO0) == 0)         //������
    {
        return 1;
    }

    HAL_CAN_GetRxMessage(&hcan, CAN_RX_FIFO0, &RxMessage, buf);
#if 0	
    if(RxMessage.IDE == CAN_ID_STD)
	printf("StdId ID: %d\r\n", RxMessage.StdId);
    else
	printf("ExtId ID: %d\r\n", RxMessage.ExtId);
	
    printf("CAN IDE: %d\r\n", RxMessage.IDE);
    printf("CAN RTR: %d\r\n", RxMessage.RTR);
    printf("CAN DLC: %d\r\n", RxMessage.DLC);
    printf("Recv Data: ");
	
    for(i = 0; i < RxMessage.DLC; i++)
	printf("%x ",buf[i]);
	
    printf("\n");
#endif
    
    if(id != 0)
    {
        *id = RxMessage.StdId;
    }
    

    return RxMessage.DLC;
}

