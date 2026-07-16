/* USER CODE BEGIN Header */

/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "can.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

#include "bsp_UART.h"            
#include "bsp_W25Q128.h"         

#include "canif.h"
#include "boot_manager.h"
#include "inter_flashif.h"
#include "inter_flash_cfg.h"
#include "iso_tp_cfg.h"
#include "isotp.h"
#include "ymodem.h"

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

extern volatile uint8_t g_can_ota_triggered;
extern volatile uint8_t g_can_ota_ack_sent;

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
  MX_CAN_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();
  /* USER CODE BEGIN 2 */
  W25Q128_Init();                                                                 
          
  UART1_Init(115200);                                                                                                                      

	canif_init();
	
	canif_reset_timeout();
	iso_tp_init();
	
	inter_flash_cfg_init();
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
	while (1)
	{
		iso_tp_server();
		
		canif_poll_rx_debug();
		
		iso_tp_process_write_queue();
		
		if (g_can_ota_triggered)
		{
			printf("[OTA] Received OTA trigger command!\r\n");
			g_can_ota_triggered = 0;
		}
		
		if (g_can_ota_ack_sent)
		{
			printf("[OTA] OTA ACK sent (ID=0x0D3)\r\n");
			g_can_ota_ack_sent = 0;
		}
		
		if(canif_is_timeout())
		{
			 printf("CAN Timeout, Jumping to APP...\r\n");
       HAL_Delay(100);
            
       boot_check_stack2jump_app(INTER_FLASH_APP_ADDR);
            
       printf("Jump to APP failed!\r\n");
       canif_reset_timeout();
		
		}
		
		if (UART1_GetRxNum() > 0)
		{
			uint16_t rx_len = UART1_GetRxNum();
			uint8_t *rx_data = UART1_GetRxData();
			
			printf("[DEBUG] UART1 received %d bytes:", rx_len);
			for (uint16_t i = 0; i < rx_len && i < 16; i++)
			{
				printf(" %02X", rx_data[i]);
			}
			printf("\r\n");
			
			if (rx_len >= 4)
			{
				printf("[DEBUG] First 4 bytes: %02X %02X %02X %02X\r\n", 
				       rx_data[0], rx_data[1], rx_data[2], rx_data[3]);
				
				if (rx_data[0] == 0xAF && rx_data[1] == 0x00 && 
				    rx_data[2] == 0x01 && rx_data[3] == 0xFA)
				{
					printf("[DEBUG] OTA trigger command MATCHED!\r\n");
					UART1_SendString("Upgrade ack\r\n");
					
					while (!(USART1->SR & (1 << 6)));
					while ((USART1->SR & (1 << 7)));
					
					UART1_ClearRx();
					
					USART1->CR1 &= ~(1 << 5);
					USART1->CR1 &= ~(1 << 4);
					
					uint32_t firmware_size = 0;
					Ymodem_Receive(&firmware_size);
					printf("[DEBUG] Ymodem receive done, size=%d\r\n", firmware_size);
					
					USART1->CR1 |= (1 << 5);
					USART1->CR1 |= (1 << 4);
					UART1_ClearRx();
				}
				else
				{
					printf("[DEBUG] Not OTA trigger command (expected: AF 00 01 FA)\r\n");
				}
			}
			UART1_ClearRx();
		}
		
		HAL_GPIO_TogglePin(LED_RED_GPIO_Port, LED_RED_Pin);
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
/* �����û����룬����д����Ե�BEGIN��ENDע����֮�䣬������������ʱ�ᱻɾ�� */

/******************************************************************************
 * ��  ���� HAL_GPIO_EXTI_Callback
 * ��  �ܣ� EXTI�жϻص�����
 * ��  ���� uint16_t  GPIO_Pin    ���ű�ţ�������Χ��GPIO_Pin_0 ~ GPIO_Pin_15
 * ����ֵ�� ��
 * ��  ע�� CubeMX���ɵĴ�����˼ά�ͷ���ϣ���ʹ�ñ�׼���дʱ�кܴ������
 *          1������ǻص������������жϷ������������ĵ��ã�EXTIx_IRQHandler() > HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_x) > HAL_GPIO_EXTI_Callback(GPIO_PIN_x)
 *          2������ʹ������������ƣ���Ϊ����CubeMX����ʱ���ѱ�д���˸��ֺ������á�����������(��stm32xx_hal_gpio.c�ĵײ�); ��������ԭ��������������룬������д������
 *          3���ж����������󣬱��������Զ����ã���������˹�����; Ҳ��������жϱ�־��������ΪHAL_GPIO_EXTI_IRQHandler()���������в���;
 *          4�����ɵ�����EXTI�жϷ���������ͳһ������������������ű��������
 *          5���жϲ��������������ű�ţ�����֪�����ĸ��ⲿ�ж��߲������ж��ź�
******************************************************************************/
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == KEY_1_Pin)                                  // ����1 �������ж��źţ�KEY_1��PA0����ʱ����������ʱ�ߵ�ƽ�������ش���
    {
        HAL_GPIO_TogglePin(LED_RED_GPIO_Port, LED_RED_Pin);     // ��ת��ɫLED��
        printf("KEY_1 ����\r");                                 // ͨ���������������ʾ
    }

    if (GPIO_Pin == KEY_2_Pin)                                  // ����2 �������ж��źţ�KEY_2��PA1����ʱ����������ʱ�͵�ƽ���½��ش���
    {
        HAL_GPIO_TogglePin(LED_RED_GPIO_Port, LED_RED_Pin);     // ��ת��ɫLED��
        printf("KEY_2 ����\r");                                 // ͨ���������������ʾ
    }

    if (GPIO_Pin == KEY_3_Pin)                                  // ����3 �������ж��źţ�KEY_3��PA4����ʱ���������µ͸ߵ�ƽ���½��ش���
    {
        HAL_GPIO_TogglePin(LED_RED_GPIO_Port, LED_RED_Pin);     // ��ת��ɫLED��
        printf("KEY_3 ����\r");                                 // ͨ���������������ʾ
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
