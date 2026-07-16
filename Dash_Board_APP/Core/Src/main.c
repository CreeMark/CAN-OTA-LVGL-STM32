/* USER CODE BEGIN Header */

/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "can.h"
#include "rtc.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

#include "ui.h"

#include "bsp_UART.h"                   
#include "bsp_lcd_ili9341.h"    
#include "bsp_xpt2046.h"        

#include "canif.h"
#include "can_handle.h"

#include "inter_flash_cfg.h"

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
RTC_TimeTypeDef rtc_time_t;								// hour,min,second
RTC_DateTypeDef rtc_date_t;								// year,mouth,day
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
    
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
uint32_t g_lvTick = 0;
uint32_t g_timeTick = 0;
uint8_t g_timeBuff[15] = {0};
uint8_t g_dateBuff[15] = {0};

uint32_t rpm_value,water_temp_value,safty_belt_value,
				 light_value,turn_light_value,date_value,time_value;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */



/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{
  /* USER CODE BEGIN 1 */
  __enable_irq();    // Bootloader跳转前关闭了全局中断，APP必须尽早恢复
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
  MX_RTC_Init();
  MX_TIM6_Init();
  MX_USART1_UART_Init();
  MX_CAN_Init();
  /* USER CODE BEGIN 2 */
    

  HAL_GPIO_WritePin(LED_RED_GPIO_Port, LED_RED_Pin, GPIO_PIN_SET);                

  UART1_Init(115200);                                                             
  W25Q128_Init();                                                                 

  LCD_Init();                                                                     
  LCD_SetDir(LCD_DIR);                                                           

  XPT2046_Init(LCD_GetWidth(), LCD_GetHeight(), LCD_GetDir());                    

  lv_init();
	lv_port_disp_init();
	lv_port_indev_init();
	ui_init();
	
	HAL_TIM_Base_Start_IT(&htim6);																// 开启定时器
	
	canif_init();			// CAN初始化(含Filter配置+中断+启动)
		
	printf("\t\t\t DashBoard APP(uart1) \t\t\t\n");
	printf("----------------------------------------------------------------\r\n");
  printf("\t\tflash cfg size:%d\r\n", sizeof(inter_flash_cfg_param_typeDef));
  printf("----------------------------------------------------------------\r\n");
		
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
    while (1)
    {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
			/* [DBG-PHASE1] 阶段1:验证主循环是否在跑,每500ms打一次 */
			static uint32_t dbg_loop_cnt = 0;
			if (HAL_GetTick() - dbg_loop_cnt > 500)
			{
				dbg_loop_cnt = HAL_GetTick();
				printf("[DBG] LOOP tick=%lu\r\n", HAL_GetTick());
			}

			if(get_ota_flag() == 1)
			{
				inter_flash_cfg_set_app_update_flag(1);			//  设置升级标志（写操作）
				printf("Flashing... \n");
				HAL_Delay(1000);
				HAL_NVIC_SystemReset();                     //  给MCU发出一个复位请求
			}
			
			if(HAL_GetTick() - g_lvTick > 5)							//  LVGL需要每5ms调用一次
      {
				g_lvTick = HAL_GetTick();
				
				lv_timer_handler();
				
			}
				
			if(HAL_GetTick() - g_timeTick > 500)					//	每隔500ms更新时间日期显示
			{
				g_timeTick = HAL_GetTick();
				HAL_RTC_GetTime(&hrtc,&rtc_time_t,RTC_FORMAT_BIN);
				sprintf((char *)g_timeBuff,"%2u:%2u:%2u",rtc_time_t.Hours,
																								 rtc_time_t.Minutes,
																								 rtc_time_t.Seconds
				);
				
				HAL_RTC_GetDate(&hrtc,&rtc_date_t,RTC_FORMAT_BIN);
				sprintf((char *)g_dateBuff,"20%2u-%2u-%2u",rtc_date_t.Year,
																									 rtc_date_t.Month,
																									 rtc_date_t.Date
				);
				
				ui_set_date_time_value(g_dateBuff,g_timeBuff);
			}
			
			Can_Handle();																	//	 不断获取CAN帧
			
			/****************************** UI更新 ******************************/
			if(ui_get_rpm_value(&rpm_value) == 0)				  //	 仪表盘指针角度变化
			{
				ui_set_rpm_angle(rpm_value);
			}
			if(ui_get_water_temp_value(&water_temp_value) == 0)  //水温图标状态
			{
				ui_set_water_temp_color(water_temp_value);		
			}
		
			if(ui_get_safty_belt_value(&safty_belt_value) == 0)   //安全带图标状态
			{
				ui_set_safty_belt_color(safty_belt_value);
			}
		
			if(ui_get_light_value(&light_value) == 0)             //近远光灯图标状态
			{	
				ui_set_light_color(light_value);
			}	
		
			if(ui_get_turn_light_value(&turn_light_value) == 0)   //转向灯图标状态
			{
				ui_set_turn_light_color(turn_light_value);
			}		
			if(ui_get_date_value(&date_value) == 0) 							//日期更新
			{				
				RTC_DateTypeDef struct_rtc_set_date;
			
				struct_rtc_set_date.Year = ((date_value >> 16) & 0xff);
				struct_rtc_set_date.Month = ((date_value >> 8) & 0xff);
				struct_rtc_set_date.Date = ((date_value >> 0) & 0xff);
			
			  if (HAL_RTC_SetDate(&hrtc, &struct_rtc_set_date, RTC_FORMAT_BIN) != HAL_OK)
				{
						Error_Handler();
				}
			}	

			if(ui_get_time_value(&time_value) == 0)  							//时间更新
			{
				RTC_TimeTypeDef struct_rtc_set_time;
			
				struct_rtc_set_time.Hours = ((time_value >> 24) & 0xff);
				struct_rtc_set_time.Minutes = ((time_value >> 16) & 0xff);
				struct_rtc_set_time.Seconds = ((time_value >> 8) & 0xff);
			
				if (HAL_RTC_SetTime(&hrtc, &struct_rtc_set_time, RTC_FORMAT_BIN) != HAL_OK)
				{
						Error_Handler();
				}
			}		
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
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_LSI|RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.LSIState = RCC_LSI_ON;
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
  PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_RTC;
  PeriphClkInit.RTCClockSelection = RCC_RTCCLKSOURCE_LSI;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6)
    {
        /* [DBG-PHASE2] 阶段2:验证TIM6中断是否进入,每秒打一次 */
        static uint32_t dbg_tim6_cnt = 0;
        if (++dbg_tim6_cnt >= 1000)
        {
            dbg_tim6_cnt = 0;
            printf("[DBG] TIM6 tick=%lu\r\n", HAL_GetTick());
        }

        lv_tick_inc(1);  // 每1ms递增LVGL内部时钟
    }
}


void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == KEY_1_Pin)                                  
    {
        HAL_GPIO_TogglePin(LED_RED_GPIO_Port, LED_RED_Pin);     
        printf("KEY_1 ����\r");                                 
        XPT2046_ReCalibration();                                
    }

    if (GPIO_Pin == KEY_2_Pin)                                  
    {
        HAL_GPIO_TogglePin(LED_RED_GPIO_Port, LED_RED_Pin);     
        printf("KEY_2 ����\r");                                 
    }

    if (GPIO_Pin == KEY_3_Pin)                                  
    {
        HAL_GPIO_TogglePin(LED_RED_GPIO_Port, LED_RED_Pin);     
        printf("KEY_3 ����\r");                                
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
