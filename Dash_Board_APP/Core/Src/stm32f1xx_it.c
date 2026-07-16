/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    stm32f1xx_it.c
  * @brief   Interrupt Service Routines.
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
#include "stm32f1xx_it.h"
/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN TD */

/* USER CODE END TD */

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
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/* External variables --------------------------------------------------------*/
extern TIM_HandleTypeDef htim6;
/* USER CODE BEGIN EV */

/* USER CODE END EV */

/******************************************************************************/
/*           Cortex-M3 Processor Interruption and Exception Handlers          */
/******************************************************************************/
/**
  * @brief This function handles Non maskable interrupt.
  */
void NMI_Handler(void)
{
  /* USER CODE BEGIN NonMaskableInt_IRQn 0 */

  /* USER CODE END NonMaskableInt_IRQn 0 */
  /* USER CODE BEGIN NonMaskableInt_IRQn 1 */
   while (1)
  {
  }
  /* USER CODE END NonMaskableInt_IRQn 1 */
}

/**
  * @brief This function handles Hard fault interrupt.
  */
void HardFault_Handler(void)
{
  /* USER CODE BEGIN HardFault_IRQn 0 */
  /* [DBG-PHASE4] HardFault 诊断钩子:直接寄存器写 USART1,打印 LR/PC/HFSR/CFSR/BFAR/MMFAR */

  /* 等 USART1 TXE 空闲,把单字节写出去 */
  #define DBG_PUTCHAR(c)  do { \
      while ((USART1->SR & 0x00000040U) == 0U) {} \
      USART1->DR = (uint16_t)(c); \
  } while (0)

  /* 打印 32 位十六进制:0x12345678 */
  #define DBG_PUTHEX(v)  do { \
      DBG_PUTCHAR('0'); DBG_PUTCHAR('x'); \
      for (int _i = 7; _i >= 0; _i--) { \
          uint8_t _d = ((uint32_t)(v) >> (_i * 4)) & 0xFu; \
          DBG_PUTCHAR((_d < 10) ? ('0' + _d) : ('A' + _d - 10)); \
      } \
  } while (0);

  /* 读 LR / PC(Cortex-M3 在异常时 LR 有效,PC 用 MSP 栈回溯) */
  /* ⚠️ armcc V5.06 update 7 的 __asm{} inline assembler 不识别 LR 关键字
     (报 #20: identifier "LR" is undefined),
     改用 __return_address() 内建函数直接读 LR 寄存器的当前值
     (进入 HardFault_Handler 时,LR 就是 EXC_RETURN,如 0xFFFFFFF1/0xFFFFFFF9) */
  uint32_t lr_val = __return_address();   // armcc 内建函数,等价于 MOV Rd, LR
  uint32_t sp_val = __get_MSP();          // 获取主栈指针(MSP)


  /* 栈上第一个 32-bit 一般是触发 fault 时的 PC 压栈值 */
  uint32_t stacked_pc = *((volatile uint32_t *)sp_val);

  /* 读 fault 状态寄存器 */
  uint32_t hfsr  = SCB->HFSR;
  uint32_t cfsr  = SCB->CFSR;
  uint32_t bfar  = SCB->BFAR;
  uint32_t mmfar = SCB->MMFAR;

  DBG_PUTCHAR('\r'); DBG_PUTCHAR('\n');
  DBG_PUTCHAR('['); DBG_PUTCHAR('H'); DBG_PUTCHAR('F'); DBG_PUTCHAR(']'); DBG_PUTCHAR(' ');
  DBG_PUTCHAR('L'); DBG_PUTCHAR('R'); DBG_PUTCHAR('=');
  DBG_PUTHEX(lr_val);
  DBG_PUTCHAR(' ');
  DBG_PUTCHAR('P'); DBG_PUTCHAR('C'); DBG_PUTCHAR('=');
  DBG_PUTHEX(stacked_pc);
  DBG_PUTCHAR(' ');
  DBG_PUTCHAR('H'); DBG_PUTCHAR('F'); DBG_PUTCHAR('S'); DBG_PUTCHAR('R'); DBG_PUTCHAR('=');
  DBG_PUTHEX(hfsr);
  DBG_PUTCHAR(' ');
  DBG_PUTCHAR('C'); DBG_PUTCHAR('F'); DBG_PUTCHAR('S'); DBG_PUTCHAR('R'); DBG_PUTCHAR('=');
  DBG_PUTHEX(cfsr);
  DBG_PUTCHAR(' ');
  DBG_PUTCHAR('B'); DBG_PUTCHAR('F'); DBG_PUTCHAR('A'); DBG_PUTCHAR('R'); DBG_PUTCHAR('=');
  DBG_PUTHEX(bfar);
  DBG_PUTCHAR(' ');
  DBG_PUTCHAR('M'); DBG_PUTCHAR('M'); DBG_PUTCHAR('F'); DBG_PUTCHAR('A'); DBG_PUTCHAR('R'); DBG_PUTCHAR('=');
  DBG_PUTHEX(mmfar);
  DBG_PUTCHAR('\r'); DBG_PUTCHAR('\n');

  #undef DBG_PUTCHAR
  #undef DBG_PUTHEX

  /* USER CODE END HardFault_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_HardFault_IRQn 0 */
    /* USER CODE END W1_HardFault_IRQn 0 */
  }
}

/**
  * @brief This function handles Memory management fault.
  */
void MemManage_Handler(void)
{
  /* USER CODE BEGIN MemoryManagement_IRQn 0 */

  /* USER CODE END MemoryManagement_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_MemoryManagement_IRQn 0 */
    /* USER CODE END W1_MemoryManagement_IRQn 0 */
  }
}

/**
  * @brief This function handles Prefetch fault, memory access fault.
  */
void BusFault_Handler(void)
{
  /* USER CODE BEGIN BusFault_IRQn 0 */

  /* USER CODE END BusFault_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_BusFault_IRQn 0 */
    /* USER CODE END W1_BusFault_IRQn 0 */
  }
}

/**
  * @brief This function handles Undefined instruction or illegal state.
  */
void UsageFault_Handler(void)
{
  /* USER CODE BEGIN UsageFault_IRQn 0 */

  /* USER CODE END UsageFault_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_UsageFault_IRQn 0 */
    /* USER CODE END W1_UsageFault_IRQn 0 */
  }
}

/**
  * @brief This function handles System service call via SWI instruction.
  */
void SVC_Handler(void)
{
  /* USER CODE BEGIN SVCall_IRQn 0 */

  /* USER CODE END SVCall_IRQn 0 */
  /* USER CODE BEGIN SVCall_IRQn 1 */

  /* USER CODE END SVCall_IRQn 1 */
}

/**
  * @brief This function handles Debug monitor.
  */
void DebugMon_Handler(void)
{
  /* USER CODE BEGIN DebugMonitor_IRQn 0 */

  /* USER CODE END DebugMonitor_IRQn 0 */
  /* USER CODE BEGIN DebugMonitor_IRQn 1 */

  /* USER CODE END DebugMonitor_IRQn 1 */
}

/**
  * @brief This function handles Pendable request for system service.
  */
void PendSV_Handler(void)
{
  /* USER CODE BEGIN PendSV_IRQn 0 */

  /* USER CODE END PendSV_IRQn 0 */
  /* USER CODE BEGIN PendSV_IRQn 1 */

  /* USER CODE END PendSV_IRQn 1 */
}

/**
  * @brief This function handles System tick timer.
  */
void SysTick_Handler(void)
{
  /* USER CODE BEGIN SysTick_IRQn 0 */

  /* USER CODE END SysTick_IRQn 0 */
  HAL_IncTick();
  /* USER CODE BEGIN SysTick_IRQn 1 */

  /* USER CODE END SysTick_IRQn 1 */
}

/******************************************************************************/
/* STM32F1xx Peripheral Interrupt Handlers                                    */
/* Add here the Interrupt Handlers for the used peripherals.                  */
/* For the available peripheral interrupt handler names,                      */
/* please refer to the startup file (startup_stm32f1xx.s).                    */
/******************************************************************************/

/**
  * @brief This function handles EXTI line0 interrupt.
  */
void EXTI0_IRQHandler(void)
{
  /* USER CODE BEGIN EXTI0_IRQn 0 */

  /* USER CODE END EXTI0_IRQn 0 */
  HAL_GPIO_EXTI_IRQHandler(KEY_1_Pin);
  /* USER CODE BEGIN EXTI0_IRQn 1 */

  /* USER CODE END EXTI0_IRQn 1 */
}

/**
  * @brief This function handles EXTI line1 interrupt.
  */
void EXTI1_IRQHandler(void)
{
  /* USER CODE BEGIN EXTI1_IRQn 0 */

  /* USER CODE END EXTI1_IRQn 0 */
  HAL_GPIO_EXTI_IRQHandler(KEY_2_Pin);
  /* USER CODE BEGIN EXTI1_IRQn 1 */

  /* USER CODE END EXTI1_IRQn 1 */
}

/**
  * @brief This function handles EXTI line4 interrupt.
  */
void EXTI4_IRQHandler(void)
{
  /* USER CODE BEGIN EXTI4_IRQn 0 */

  /* USER CODE END EXTI4_IRQn 0 */
  HAL_GPIO_EXTI_IRQHandler(KEY_3_Pin);
  /* USER CODE BEGIN EXTI4_IRQn 1 */

  /* USER CODE END EXTI4_IRQn 1 */
}

/**
  * @brief This function handles TIM6 global interrupt.
  */
void TIM6_IRQHandler(void)
{
  /* USER CODE BEGIN TIM6_IRQn 0 */

  /* USER CODE END TIM6_IRQn 0 */
  HAL_TIM_IRQHandler(&htim6);
  /* USER CODE BEGIN TIM6_IRQn 1 */

  /* USER CODE END TIM6_IRQn 1 */
}

/* USER CODE BEGIN 1 */

/* USER CODE END 1 */
