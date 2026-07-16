#include "boot_manager.h"
#include "stm32f1xx_hal.h"
#include "can.h"
#include "usart.h"
#include "stdio.h"

#define AC5_MODE			1

	
typedef void (*APP_FUNC)(void); 				//函数指针类型定义

#if (AC5_MODE == 1)			//AC5
__asm void MSR_MSP(uint32_t addr)
{
    MSR MSP, r0
    BX r14;
}
#else			//AC6
void MSR_MSP(uint32_t addr) 
{
    __ASM("MSR MSP, r0"); 
    __ASM("BX r14");
}
#endif


/* CLOSE_ALL_INT 已移除：仅设PRIMASK不能清除NVIC使能位，
   改用上方NVIC->ICER/ICPR循环彻底禁用所有IRQ */


uint8_t boot_check_stack2jump_app(uint32_t addr)
{
    // 1. 检查栈顶地址合法性
    if (((*(__IO uint32_t *)addr) & 0x2FFE0000) != 0x20000000) {
        printf("APP Not Found!\r\n");
        return 0;
    }

    // 2. 反初始化已使用的外设，避免APP中状态冲突
    HAL_CAN_Stop(&hcan);                    // 停止CAN
    HAL_CAN_DeInit(&hcan);                  // 反初始化CAN
    HAL_UART_DeInit(&huart1);               // 反初始化UART1
    HAL_UART_DeInit(&huart2);               // 反初始化UART2
    HAL_DeInit();                           // 反初始化所有HAL外设

    // 3. ⚠️ 禁用所有NVIC中断并清除挂起标志，防止残留使能位影响APP
    //    仅靠__disable_irq()(PRIMASK)只全局屏蔽，NVIC Enable位仍为1，
    //    APP调用__enable_irq()后残留中断会触发，若APP缺对应Handler则死机
    for (uint8_t i = 0; i < 8; i++)
    {
        NVIC->ICER[i] = 0xFFFFFFFFUL;      // 禁用所有IRQ (Interrupt Clear Enable)
        NVIC->ICPR[i] = 0xFFFFFFFFUL;      // 清除所有挂起标志 (Interrupt Clear Pending)
    }
    __disable_irq();
    HAL_RCC_DeInit();                       // 复位RCC到默认状态

    // 4. 设置 MSP
    __set_MSP(*(volatile uint32_t *)addr);

    // 5. 设置 VTOR，将向量表偏移到 APP 起始地址
    SCB->VTOR = addr;

    // 6. 获取复位地址并跳转
    void (*jump2app)(void) = (void (*)(void)) (*(volatile uint32_t *)(addr + 4));
    jump2app();
		
    // 不会执行到这里
    return 0;
}
#if 0

#endif
