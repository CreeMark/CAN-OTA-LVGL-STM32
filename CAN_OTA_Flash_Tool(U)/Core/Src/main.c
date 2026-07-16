/* USER CODE BEGIN Header */
/**
 ******************************************************************************
 * @file           : main.c
 * @brief          : Main program body
 ******************************************************************************
 * @attention
 *
 * Copyright (c) 2024 STMicroelectronics.
 * All rights reserved.
 *
 * This software is licensed under terms that can be found in the LICENSE file
 * in the root directory of this software component.
 * If no LICENSE file comes with this software, it is provided AS-IS.
 *
 ******************************************************************************
 */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "can.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "boot_manager.h"
#include "inter_flashif.h"
#include "inter_flash_cfg.h"
#include "ymodem.h"
#include "common.h"
#include <stdio.h>


#include "common.h"
#include "canif.h"
#include "isotp.h"
#include "iso_tp_cfg.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */
uint8_t ymodule_run_flag = 0; // 
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
#define OTA_CALL_MAX_WAIT           (5*1000)            //
#define OTA_TRIGGER_RESEND_MS       (200)
uint8_t tx_data[8] ={0};

static uint8_t pData[128];
static uint8_t ota_call_flag = 0;           //
static uint32_t ota_call_tick = 0;           //
static uint8_t ota_ack_sent_flag = 0;        // 0x0D3 ACK 是否已转发给PC（防止重复发'C'）

// ⚠️ 阶段4新增: 0x0B3 重发机制 (配套主控阶段2保护)
// 旧逻辑: 收到 AF 00 01 FA 只发一次 0x0B3, 主控没收到就烧录失败
// 新逻辑: 启动"OTA 触发期", 200ms 一次重发 0x0B3
//         收到主控 0x0D3 ACK 或 5 秒超时后停止
// 目的: 支持"先复位主控, 再点烧录"工作流
//       (主控从 APP 跳到 Bootloader 后 CAN 初始化需要几十 ms, 一次发送可能漏)
#define OTA_TRIGGER_RESEND_MS   200          // 重发周期 200ms
static uint32_t ota_call_last_send_tick = 0;// 上次发送 0x0B3 的时间

// ⚠️ 阶段3新增: BUSOFF 恢复计数 + quiescent (静默) 状态
// 升级器单独运行 (没接主控) 时, BUSOFF → 恢复 → 失败 → BUSOFF 会无限循环
// 连续 N 次恢复后, 判定为"无主控", 进入 quiescent: 停止主动恢复 + 停止 0x020 测试
// 30s 一次 [CAN QUIESCENT] 提示用户设备还活着
// 断电重启可恢复 (静态变量在 reset 时清零)
#define BUSOFF_RECOVERY_THRESHOLD 3
static uint8_t busoff_recovery_count = 0;
static uint8_t can_quiescent = 0;            // 0=正常, 1=静默

// ⚠️ USART2→CAN 协议状态机
// 0=等待协议头, 10-12=OTA触发(AF xxx FA), 20-23=CAN数据帧(CC DLC ID DATA)
// 协议:
//   - OTA 触发: AF 00 01 FA (4 字节)
//   - CAN 数据: CC DLC ID_LO ID_HI + DATA[0..7] (最多 12 字节)
static uint8_t usart2_rx_phase = 0;
static uint8_t usart2_rx_can_dlc = 0;
static uint16_t usart2_rx_can_id = 0;
static uint8_t usart2_rx_can_data[8] = {0};
static uint8_t usart2_rx_can_data_idx = 0;

// ⚠️ USART2 软接收缓冲区 (非阻塞轮询方式)
// CH340 接 USART2 (PA2/PA3), 用阻塞 HAL_UART_Receive 会导致主循环卡顿
// 改用 __HAL_UART_GET_FLAG 轮询单字节, 存到软缓冲区
#define USART2_RX_BUF_SIZE 32
static uint8_t usart2_rx_buf[USART2_RX_BUF_SIZE];
static volatile uint16_t usart2_rx_head = 0;  // 写指针
static volatile uint16_t usart2_rx_tail = 0;  // 读指针

// ⚠️ USART1 软接收缓冲区 (当前悬空, 保留代码便于将来使用)
#define USART1_RX_BUF_SIZE 32
static uint8_t usart1_rx_buf[USART1_RX_BUF_SIZE];
static volatile uint16_t usart1_rx_head = 0;
static volatile uint16_t usart1_rx_tail = 0;
static uint8_t usart1_rx_byte = 0;

// ⚠️ USART2 IT 单字节接收缓冲 (阶段1新增)
// HAL_UART_Receive_IT 每收满 1 字节触发一次 RxCplt 回调
// 阶段1之前用 __HAL_UART_GET_FLAG 轮询,4 字节 burst 会被 printf 阻塞期间丢失
// 改 IT 后硬件自动接收,软件只负责及时取走
static uint8_t usart2_rx_byte = 0;

// ⚠️ 阶段2重写: [USART2 RX] 打印专用 ring buffer (替代阶段1.5的单 flag)
// 阶段1.5 用单 flag 会被快速 burst 覆盖, 4 字节里只能打第 1 和最后 1 个
// 16 字节容量足够 OTA 触发 (4字节) + 后续数据帧 (12字节) 余量
// 注意: 这是显示路径, 数据路径还是 usart2_rx_buf
#define USART2_PRINT_BUF_SIZE 16
static uint8_t usart2_print_buf[USART2_PRINT_BUF_SIZE];
static volatile uint16_t usart2_print_head = 0;  // IT 推入
static volatile uint16_t usart2_print_tail = 0;  // main 循环 drain

// ⚠️ 阶段2新增: CAN 接收软缓冲区 (中断方式)
// 原因: USB升级器没有实现 CAN 中断回调, 帧只能靠主循环轮询, printf 阻塞时会丢帧
// 方案: 中断回调中将帧存入软缓冲区, 主循环从缓冲区取帧处理
#define CAN_RX_BUF_SIZE 16
typedef struct {
    uint32_t id;
    uint8_t data[8];
    uint8_t len;
} CanRxFrame;
static CanRxFrame can_rx_buf[CAN_RX_BUF_SIZE];
static volatile uint16_t can_rx_head = 0;
static volatile uint16_t can_rx_tail = 0;

/* USER CODE END 0 */

/**
 * @brief ⚠️ 阶段1新增: OTA 触发前 CAN 准备函数
 * 在 OTA 触发分支调用 CAN1_Send_Msg 前必须调一次, 解决 quiescent 卡死问题
 * 作用:
 *   1. 打印当前 CAN ESR 寄存器状态 (让用户看到 CAN 是不是 BUSOFF)
 *   2. 调 canif_check_busoff_recovery() 强制恢复 CAN
 *   3. 如果之前处于 quiescent, 解除 quiescent + 清零 BUSOFF 恢复计数
 *   4. 打印解除 quiescent 提示 (告诉用户是 quiescent 卡死了)
 */
static void _prepare_can_for_ota_trigger(const char *src)
{
    // 1. 打印发送前 ESR 状态
    uint32_t esr = hcan.Instance->ESR;
    uint32_t is_busoff = (esr & CAN_ESR_BOFF) ? 1 : 0;
    uint32_t tec = (esr >> 16) & 0xFF;
    uint32_t rec = (esr >> 24) & 0xFF;
    printf("[OTA TRIGGER %s] CAN pre-state: BOFF=%lu, TEC=%lu, REC=%lu, quiescent=%d\r\n",
           src, is_busoff, tec, rec, can_quiescent);

    // 2. 强制恢复 CAN (如果处于 BUSOFF 会复位 RCC + 重新初始化)
    uint8_t recovered = canif_check_busoff_recovery();
    if (recovered)
    {
        printf("[OTA TRIGGER %s] CAN BUSOFF 恢复完成, 准备发 0x0B3\r\n", src);
    }

    // 3. 解除 quiescent 状态 (让后续 0x020 测试帧也恢复)
    if (can_quiescent)
    {
        printf("[OTA TRIGGER %s] 解除 quiescent 状态, 恢复 BUSOFF 计数清零 (累计=%d)\r\n",
               src, busoff_recovery_count);
        can_quiescent = 0;
        busoff_recovery_count = 0;
    }
}

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART1_UART_Init();
  MX_CAN_Init();
  MX_USART2_UART_Init();
  /* USER CODE BEGIN 2 */
  // ⚠️ 禁用启动打印,避免干扰CAN透传数据流
  // printf("uart1:usb tool...\r\n");
  // HAL_UART_Transmit(&huart2, "uart2:usb tool...\r\n", strlen("uart2:usb tool\r\n"), 0xff);
  
  canif_init();
  iso_tp_init();

  // ⚠️ 注释掉: 当前 CH340 接的是 USART2 (PA2/PA3), USART1 (PA9/PA10) 悬空
  // 悬空的 UART RX 引脚会产生大量虚假中断, 把 CPU 饿死, 导致主循环无法运行
  // 如果未来需要接 USART1, 再取消注释
  // HAL_UART_Receive_IT(&huart1, &usart1_rx_byte, 1);

  // ⚠️ 阶段1新增: 启动 USART2 IT 接收, 1 字节/次, 收完触发 HAL_UART_RxCpltCallback
  // 必须在主循环启动前使能, 否则 4 字节 burst 的第一个字节进不来
  HAL_UART_Receive_IT(&huart2, &usart2_rx_byte, 1);

  while (1)
  {
    // ⚠️ 阶段2删除: 调试 LOOP 打印 (阶段1已确认主循环正常)
    // 原代码每 500ms 打一次 "LOOP", 正式版不需要这种自证
    // 排查时临时加回来即可
    /*
    static uint32_t loop_tick = 0;
    if (HAL_GetTick() - loop_tick >= 500)
    {
      loop_tick = HAL_GetTick();
      printf("LOOP\r\n");
    }
    */

    // ============================================
    // ⚠️ 删除: USART1 接收处理 (已改用USART1输出调试信息)
    // 原代码: USART1接收OTA触发/CAN数据帧, 现已不需要
    // 修改后: USART1只用于printf输出调试信息, 所有CAN透传走USART2
    // ============================================

    // ============================================
    // ⚠️ USART2 接收: 阶段1起改走 IT 模式, 本块不再轮询 RXNE
    // 字节由 HAL_UART_RxCpltCallback 存到 usart2_rx_buf
    // 主循环只负责从软缓冲里 4 字节一组解析协议
    // ============================================
    {
      // ⚠️ 阶段2重写: drain 打印 ring buffer 替代单 flag
      // 阶段1.5 用 if-flag 只能打 1 个字节, 这里 while-drain 打完全部
      while (usart2_print_head != usart2_print_tail)
      {
        uint8_t print_byte = usart2_print_buf[usart2_print_tail];
        usart2_print_tail = (usart2_print_tail + 1) % USART2_PRINT_BUF_SIZE;
        printf("[USART2 RX] 0x%02X\r\n", print_byte);
      }

      // ⚠️ 阶段2删除: PA3 LEVEL 调试 print (阶段1已确认 PA3 正常)
      // 原代码每 500ms 读一次 PA3, 实际接线正确后这个调试无意义
      /*
      static uint32_t gpio_debug_tick = 0;
      if (HAL_GetTick() - gpio_debug_tick >= 500)
      {
        gpio_debug_tick = HAL_GetTick();
        uint8_t pa3_level = HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_3);
        printf("[PA3 LEVEL] %d (0=低, 1=高)\r\n", pa3_level);
      }
      */

      // ⚠️ 阶段1删除: 轮询 USART2 RXNE 的整段代码
      // 原代码用 __HAL_UART_GET_FLAG + printf, 每字节 printf 阻塞 1.4ms
      // 4 字节 burst 在第一字节 printf 期间, 后 3 字节被硬件覆盖丢失
      // 现在改 IT, 硬件自动接收, 字节进 usart2_rx_buf 由回调处理
    }

    // ============================================
    // ⚠️ 从 USART2 软缓冲区读字节处理协议
    // ============================================
    {
      uint16_t head = usart2_rx_head;
      uint16_t tail = usart2_rx_tail;
      uint16_t avail = (head >= tail) ? (head - tail) : (USART2_RX_BUF_SIZE - tail + head);

      while (avail >= 1)
      {
        uint8_t byte = usart2_rx_buf[usart2_rx_tail];
        usart2_rx_tail = (usart2_rx_tail + 1) % USART2_RX_BUF_SIZE;
        avail--;

        if (usart2_rx_phase == 0)
        {
          if (byte == 0xAF)
          {
            pData[0] = byte;
            usart2_rx_phase = 10;
          }
          else if (byte == 0xCC)
          {
            pData[0] = byte;
            usart2_rx_phase = 20;
          }
        }
        else if (usart2_rx_phase == 10)
        {
          pData[1] = byte;
          usart2_rx_phase = 11;
        }
        else if (usart2_rx_phase == 11)
        {
          pData[2] = byte;
          usart2_rx_phase = 12;
        }
        else if (usart2_rx_phase == 12)
        {
          pData[3] = byte;
          if (pData[3] == 0xFA && pData[2] == 0x01)
          {
            printf("OTA trigger received (USART2), sending CAN 0x0B3...\r\n");
            _prepare_can_for_ota_trigger("USART2");
            uint8_t send_msg[8] = {0xBE, 0xAD, 0xBE, 0xEF, 0x00, 0xAA, 0xAA, 0xAA};
            send_msg[4] = 0x01;
            uint8_t tx_ret = CAN1_Send_Msg(CAN_ID_CALL_OTA, (uint8_t *)send_msg, 8);
            if (tx_ret != 0)
            {
              printf("[OTA TRIGGER USART2] CAN 0x0B3 发送失败 ret=%d\r\n", tx_ret);
            }
            else
            {
              printf("[OTA TRIGGER USART2] CAN 0x0B3 入队成功, 等待主控 ACK (0x0D3)...\r\n");
            }
            ota_call_flag = 1;
            ota_ack_sent_flag = 0;  // 重置 ACK 标志, 允许下一次 OTA 触发重新发 'C'
            ota_call_tick = OTA_CALL_MAX_WAIT + HAL_GetTick();
            ota_call_last_send_tick = HAL_GetTick();
          }
          usart2_rx_phase = 0;
        }
        else if (usart2_rx_phase == 20)
        {
          usart2_rx_can_dlc = byte;
          if (usart2_rx_can_dlc > 8) usart2_rx_can_dlc = 8;
          usart2_rx_phase = 21;
        }
        else if (usart2_rx_phase == 21)
        {
          usart2_rx_can_id = byte;
          usart2_rx_phase = 22;
        }
        else if (usart2_rx_phase == 22)
        {
          usart2_rx_can_id |= ((uint16_t)byte << 8);
          printf("CAN header (USART2): ID=0x%03X, DLC=%d\r\n", usart2_rx_can_id, usart2_rx_can_dlc);
          usart2_rx_phase = 23;
          usart2_rx_can_data_idx = 0;
        }
        else if (usart2_rx_phase == 23)
        {
          usart2_rx_can_data[usart2_rx_can_data_idx++] = byte;
          if (usart2_rx_can_data_idx >= usart2_rx_can_dlc || usart2_rx_can_data_idx >= 8)
          {
            CAN1_Send_Msg(usart2_rx_can_id, usart2_rx_can_data, usart2_rx_can_dlc);
            printf("CAN TX (USART2): ID=0x%03X, DLC=%d\r\n", usart2_rx_can_id, usart2_rx_can_dlc);
            usart2_rx_phase = 0;
          }
        }
      }
    }

    // ============================================
    // ⚠️ CAN 接收 → USART2 透传 + ACK 识别
    // ⚠️ 阶段2修改: 从软缓冲区取帧, 不再直接轮询 FIFO
    // ============================================
    while (can_rx_head != can_rx_tail)
    {
        uint32_t recv_id = can_rx_buf[can_rx_tail].id;
        uint8_t recv_len = can_rx_buf[can_rx_tail].len;
        uint8_t *rxdata = can_rx_buf[can_rx_tail].data;
        can_rx_tail = (can_rx_tail + 1) % CAN_RX_BUF_SIZE;

        if (recv_len > 0 && recv_len <= 8)
        {
            if (recv_id == CAN_ID_OTA_RECV || recv_id == CAN_ID_OTA_SEND)
            {
                // ⚠️ 0x0B1/0x0B2: 主控↔PC 双向数据, 只走USART2(CAN透传专用通道)
                // 0x0B1: 主控→PC, 0x0B2: PC→主控
                // FC帧由主控发送到0x0B2, 需要转发给PC
                // ⚠️ 阶段5修改: 固定转发8字节, 不足用0填充
                // PC的_recv_can_frame期望收到8字节, FC帧只有3字节会导致解析错误
                uint8_t tx_buf[8] = {0};
                memcpy(tx_buf, rxdata, recv_len);
                HAL_UART_Transmit(&huart2, tx_buf, 8, 100);
                printf("CAN->UART: ID=0x%03X, Len=%d (tx 8 bytes)\r\n", recv_id, recv_len);
            }
            else if (recv_id == CAN_ID_CALL_OTA_ACK)
            {
                // ⚠️ 0x0D3: 主控回 ACK, 发 'C' 通知 PC 可以开始发数据
                // 只发到USART2(CAN透传专用通道), USART1保留给调试信息
                // ⚠️ 只发一次 'C', 避免主控重复 ACK 导致多个 'C' 残留在串口缓冲区
                //    这些残留的 'C' 会被上位机误判为 ISO-TP 帧 (PCI=0x4)
                if (ota_ack_sent_flag == 0)
                {
                    ota_ack_sent_flag = 1;
                    HAL_UART_Transmit(&huart2, (uint8_t *)"C", 1, 100);
                    printf("CAN ACK 0x0D3 received, sent 'C' to PC (USART2)\r\n");
                }
                else
                {
                    printf("CAN ACK 0x0D3 (duplicate, skip 'C')\r\n");
                }
                ota_call_flag = 0;
            }
            else if (recv_id == CAN_ID_CALL_OTA)
            {
                // ⚠️ 新增: 自检 - 收到自己刚发的 0x0B3
                // CAN 总线是共享介质,自己发的帧自己也会收到
                // 收到说明 USB 升级器的 CAN 发送物理层 OK
                // 收不到说明问题在 USB 升级器的 CAN 收发器/H/L 接线
                printf("[SELF RX OK] 收到自己发的 0x0B3, CAN 发送物理层OK, 升级器->主控之间有问题\r\n");
            }
            else
            {
                printf("CAN Recv (ignored): ID=0x%03X, Len=%d\r\n", recv_id, recv_len);
            }
        }
    }

    // ============================================
    // ⚠️ 阶段4重写: OTA 触发期 (重发 + 超时)
    // 旧: 收到 AF 后只发一次 0x0B3, 5s 超时
    // 新: 每 200ms 重发一次, 直到收到 ACK 或 5s 超时
    // 配套主控阶段2保护: 重复 0x0B3 不会破坏 OTA 状态
    // ============================================
    if (ota_call_flag == 1 && ota_call_tick != 0)
    {
        if (HAL_GetTick() > ota_call_tick)
        {
            // 5 秒超时, 主控没在 Bootloader 窗口内
            ota_call_flag = 0;
            ota_call_tick = 0;
            printf("[OTA TRIGGER] 5s 超时, 未收到主控 ACK (0x0D3)\r\n");
            printf("[OTA TRIGGER] 请检查: 1)主控是否已复位进 Bootloader 2)CAN 总线是否正常\r\n");
        }
        else if (HAL_GetTick() - ota_call_last_send_tick >= OTA_TRIGGER_RESEND_MS)
        {
            // 每 200ms 重发一次 0x0B3, 解决"主控刚启动 CAN 未就绪"丢帧问题
            ota_call_last_send_tick = HAL_GetTick();
            uint8_t send_msg[8] = {0xBE, 0xAD, 0xBE, 0xEF, 0x00, 0xAA, 0xAA, 0xAA};
            send_msg[4] = 0x01;
            uint8_t tx_ret = CAN1_Send_Msg(CAN_ID_CALL_OTA, (uint8_t *)send_msg, 8);
            printf("[OTA TRIGGER] 重发 0x0B3 (wait ACK), ret=%d\r\n", tx_ret);
        }
    }

    // ============================================
    // ⚠️ 新增: 1秒周期自动发送 0x020 测试帧 (绕过 PC/CH340)
    // 目的: 验证 USB 升级器 CAN 发送物理层是否正常
    // 测试帧 8字节 (0x11..0x88) 与模拟器的 1字节 0x020 区分开
    // 主控 CAN POLL 出现 8字节的 0x020 帧 = 升级器发送链路 OK
    // ============================================
    {
        static uint32_t test_send_tick = 0;
        if (HAL_GetTick() - test_send_tick >= 2000)
        {
            test_send_tick = HAL_GetTick();

            // ⚠️ 阶段3新增: quiescent 状态短路
            // 连续 BUSOFF 恢复超阈值后, 停止主动恢复 + 停止 0x020 测试
            // 30s 一次 [CAN QUIESCENT] 提示, 避免静默
            if (can_quiescent)
            {
                static uint32_t last_quiescent_print = 0;
                if (HAL_GetTick() - last_quiescent_print >= 30000)
                {
                    last_quiescent_print = HAL_GetTick();
                    printf("[CAN QUIESCENT] 连续 %d 次 BUSOFF, 已停止主动恢复 (断电重启可恢复)\r\n", busoff_recovery_count);
                }
            }
            else
            {
                // ⚠️ 每2秒诊断CAN状态，若Bus-Off则通过RCC复位恢复
                if (canif_check_busoff_recovery() == 0)
                {
                    // ⚠️ 阶段4新增: OTA 调用期间跳过 0x020 测试帧
                    // 原因1: 测试帧占用 TX 邮箱会延迟 0x0B3 发送
                    // 原因2: 测试帧失败会触发 BUSOFF， 中断 OTA 等待 ACK
                    // canif_check_busoff_recovery 仍然每次都调， 确保 OTA 期间 BUSOFF 也能恢复
                    if (ota_call_flag == 0)
                    {
                        // 正常状态才发测试帧
                        uint8_t test_msg[8] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
                        uint8_t ret = CAN1_Send_Msg(0x020, test_msg, 8);
                        if (ret == 0)
                            printf("[TEST TX OK] ID=0x020\r\n");
                        else
                            printf("[TEST TX FAIL] ID=0x020 ret=%d\r\n", ret);
                    }
                    else
                    {
                        // ⚠️ OTA 调用中， 跳过 0x020 测试 (2s 一次打印， 不刷屏)
                        printf("[TEST TX SKIP] OTA in progress, ota_call_flag=%d\r\n", ota_call_flag);
                    }
                }
                else
                {
                    // ⚠️ 阶段3新增: BUSOFF 恢复计数
                    // return 1 表示刚完成一次恢复
                    busoff_recovery_count++;
                    if (busoff_recovery_count >= BUSOFF_RECOVERY_THRESHOLD)
                    {
                        can_quiescent = 1;
                        printf("[CAN] 连续 %d 次 BUSOFF, 进入 quiescent 状态 (停止主动恢复)\r\n", busoff_recovery_count);
                    }
                }
            }
        }
    }

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/**
 * @brief USART 接收完成回调 (中断方式)
 * 把收到的字节存入软缓冲区, 然后重启接收
 * 阶段1扩展: 同时处理 USART1 (悬空, 保留) 和 USART2 (主用)
 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        // ⚠️ USART1 处理 (悬空, 实际不会触发, 保留代码便于将来使用)
        // 存入软缓冲区
        uint16_t next_head = (usart1_rx_head + 1) % USART1_RX_BUF_SIZE;
        if (next_head != usart1_rx_tail)  // 缓冲区未满
        {
            usart1_rx_buf[usart1_rx_head] = usart1_rx_byte;
            usart1_rx_head = next_head;
        }
        // else: 缓冲区满, 丢弃该字节 (overrun)

        // 重新启动接收
        HAL_UART_Receive_IT(&huart1, &usart1_rx_byte, 1);
    }
    else if (huart->Instance == USART2)
    {
        // ⚠️ 阶段2重写: USART2 IT 接收回调
        // 字节同时进 usart2_rx_buf (数据) 和 usart2_print_buf (打印)
        // 两个 buffer 分离, 互不干扰
        uint16_t next_head = (usart2_rx_head + 1) % USART2_RX_BUF_SIZE;
        if (next_head != usart2_rx_tail)  // 数据缓冲未满
        {
            usart2_rx_buf[usart2_rx_head] = usart2_rx_byte;
            usart2_rx_head = next_head;
        }
        // else: 数据缓冲满, 丢弃 (overrun)

        // ⚠️ 阶段2新增: 字节入打印 ring buffer
        // 阶段1.5 单 flag 被快速 burst 覆盖 (4 字节只能打第 1 和最后 1 个)
        // 16 字节 ring buffer 可以容纳完整 burst
        uint16_t next_print = (usart2_print_head + 1) % USART2_PRINT_BUF_SIZE;
        if (next_print != usart2_print_tail)  // 打印缓冲未满
        {
            usart2_print_buf[usart2_print_head] = usart2_rx_byte;
            usart2_print_head = next_print;
        }
        // else: 打印缓冲满, 丢弃打印 (数据还在 usart2_rx_buf, 不影响协议)

        // 重新启动接收下一字节
        HAL_UART_Receive_IT(&huart2, &usart2_rx_byte, 1);
    }
}

/**
 * @brief CAN 接收 FIFO0 消息挂起中断回调
 * 帧存入软缓冲区, 主循环中处理
 */
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)
{
    uint32_t recv_id = 0;
    uint8_t rxdata[8] = {0};
    uint8_t recv_len = CAN1_Recv_Msg(&recv_id, rxdata);

    if (recv_len > 0 && recv_len <= 8)
    {
        uint16_t next_head = (can_rx_head + 1) % CAN_RX_BUF_SIZE;
        if (next_head != can_rx_tail)
        {
            can_rx_buf[can_rx_head].id = recv_id;
            can_rx_buf[can_rx_head].len = recv_len;
            memcpy(can_rx_buf[can_rx_head].data, rxdata, recv_len);
            can_rx_head = next_head;
        }
    }
}

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}

#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
