#include "ymodem_porting.h"
#include "stm32f1xx_hal.h"




/**
  * @brief  Print a string on the HyperTerminal
  * @param  p_string: The string to be printed
  * @retval None
  */
void Serial_PutString(uint8_t *p_string)
{
  uint16_t length = 0;

  while (p_string[length] != '\0')
  {
    length++;
  }
  while (length--)
  {
    while (!(USART1->SR & (1 << 7)));
    USART1->DR = *p_string++;
  }
}

/**
  * @brief  Transmit a byte to the HyperTerminal
  * @param  param The byte to be sent
  * @retval HAL_StatusTypeDef HAL_OK if OK
  */
HAL_StatusTypeDef Serial_PutByte( uint8_t param )
{
  while (!(USART1->SR & (1 << 7)));
  USART1->DR = param;
  return HAL_OK;
}

HAL_StatusTypeDef Serial_Recv_data(uint8_t *pData, uint16_t Size, uint32_t Timeout)
{
    uint32_t start_time = HAL_GetTick();
    uint16_t received = 0;
    
    while (received < Size)
    {
        if (USART1->SR & (1 << 5))
        {
            pData[received++] = USART1->DR;
        }
        
        if ((HAL_GetTick() - start_time) >= Timeout)
        {
            return HAL_TIMEOUT;
        }
    }
    
    return HAL_OK;
}
