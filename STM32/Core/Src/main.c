/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2025 STMicroelectronics.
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

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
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
I2C_HandleTypeDef hi2c1;

TIM_HandleTypeDef htim2;

UART_HandleTypeDef huart2;

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_I2C1_Init(void);
static void MX_TIM2_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
#define DHT_PORT GPIOA
#define DHT_PIN GPIO_PIN_4

void DHT_SetPinOutput(void) {
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    GPIO_InitStruct.Pin = DHT_PIN;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(DHT_PORT, &GPIO_InitStruct);
}

void DHT_SetPinInput(void) {
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    GPIO_InitStruct.Pin = DHT_PIN;
    GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(DHT_PORT, &GPIO_InitStruct);
}



// you need a microsecond delay using a timer
void delay_us(uint16_t us) {
    __HAL_TIM_SET_COUNTER(&htim2, 0);
    while (__HAL_TIM_GET_COUNTER(&htim2) < us);
}




uint8_t dht_data[5];

static int dht_wait_level(GPIO_TypeDef *port, uint16_t pin,
                          GPIO_PinState level, uint32_t timeout_us)
{
    __HAL_TIM_SET_COUNTER(&htim2, 0);
    while (HAL_GPIO_ReadPin(port, pin) != level) {
        if (__HAL_TIM_GET_COUNTER(&htim2) > timeout_us) {
            return -1;
        }
    }
    return 0;
}

uint8_t DHT_Read_Once(void)
{
    uint8_t j, i;

    // start signal
    DHT_SetPinOutput();
    HAL_GPIO_WritePin(DHT_PORT, DHT_PIN, GPIO_PIN_RESET);
    HAL_Delay(18);
    HAL_GPIO_WritePin(DHT_PORT, DHT_PIN, GPIO_PIN_SET);
    delay_us(30);
    DHT_SetPinInput();

    // response: 80us low, 80us high, then low
    if (dht_wait_level(DHT_PORT, DHT_PIN, GPIO_PIN_RESET, 120) < 0) return 1;
    if (dht_wait_level(DHT_PORT, DHT_PIN, GPIO_PIN_SET,   120) < 0) return 2;
    if (dht_wait_level(DHT_PORT, DHT_PIN, GPIO_PIN_RESET, 120) < 0) return 3;

    // read 5 bytes
    for (j = 0; j < 5; j++) {
        uint8_t result = 0;
        for (i = 0; i < 8; i++) {
            // wait for bit start (LOW ended, now HIGH)
            if (dht_wait_level(DHT_PORT, DHT_PIN, GPIO_PIN_SET, 80) < 0)
                return 4;

            // measure HIGH length
            __HAL_TIM_SET_COUNTER(&htim2, 0);
            while (HAL_GPIO_ReadPin(DHT_PORT, DHT_PIN) == GPIO_PIN_SET) {
                if (__HAL_TIM_GET_COUNTER(&htim2) > 100) break;
            }
            uint32_t high_time = __HAL_TIM_GET_COUNTER(&htim2);

            if (high_time > 40) {
                // it's 1
                result |= (1 << (7 - i));
            }
        }
        dht_data[j] = result;
    }

    // checksum
    uint8_t sum = dht_data[0] + dht_data[1] + dht_data[2] + dht_data[3];
    if (sum != dht_data[4])
        return 5;

    return 0; // OK
}


#define I2C_RX_MAX 8
volatile uint8_t g_humidity = 99;
volatile uint8_t g_temperature = 99;
volatile uint8_t i2c_have_reg = 0;
volatile uint8_t i2c_reg_valid = 0;
volatile uint8_t i2c_reg = 0x00;
volatile uint8_t last_cmd_status = 0; // 0=OK else ERROR
volatile uint8_t i2c_rx_len = 0;
volatile uint8_t i2c_rx_buf[I2C_RX_MAX];

static void process_command(void) {
	last_cmd_status = 0;

	switch (i2c_reg) {
		case 0x80:
			// 0x80 - 0x9F is write from esp32 to stm32
			// do something
			break;
		default:
			last_cmd_status = 3;
			break;
	}
}

uint8_t i2c_rx_reg;
uint8_t i2c_tx_buf[2];

void I2C_PrepTx(uint8_t reg, uint8_t *len_out)
{
    switch (reg)
    {
    case 0x00: // STM32 Status
    	i2c_tx_buf[0] = 1;
    	*len_out = 1;
    	break;
    case 0x01: // main data Humidity + Temperature
    	i2c_tx_buf[0] = g_humidity;
    	i2c_tx_buf[1] = g_temperature;
    	*len_out = 2;
    	break;

    case 0x7F:
    	i2c_tx_buf[0] = last_cmd_status;
    	*len_out = 1;
    	break;

    default:
        i2c_tx_buf[0] = 0xEE;
        *len_out = 1;
        break;

    }
}


void HAL_I2C_AddrCallback(I2C_HandleTypeDef *hi2c,
                          uint8_t TransferDirection,
                          uint16_t AddrMatchCode)
{
    if (hi2c->Instance != I2C1) return;

    if (TransferDirection == I2C_DIRECTION_TRANSMIT) {
        // Master is about to WRITE a register byte (no STOP yet).
        i2c_have_reg = 0;
        i2c_rx_len = 0;
        HAL_I2C_Slave_Seq_Receive_IT(hi2c, (uint8_t*)&i2c_reg, 1, I2C_NEXT_FRAME);
        // Do not re-enable listen here; we’re inside one listen sequence.
    } else {
        // Master wants to READ (this may be an immediate read OR the read phase of a repeated-start).
        uint8_t n = 0;
        uint8_t reg = i2c_reg_valid ? i2c_reg : 0x00;  // if no reg written, default 0x00
        I2C_PrepTx(reg, &n);
        HAL_I2C_Slave_Seq_Transmit_IT(hi2c, i2c_tx_buf, n, I2C_NEXT_FRAME);
    }
}


void HAL_I2C_SlaveRxCpltCallback(I2C_HandleTypeDef *hi2c)
{
  if (hi2c->Instance != I2C1) return;

  if (!i2c_have_reg) {
    // we just received the reg byte; if it's a write-command (>=0x80),
    // receive remaining payload (unknown length from master — but we can bound it)
    i2c_have_reg = 1;
    i2c_reg_valid = 1;

    if (i2c_reg >= 0x80) {
      // prepare to receive up to I2C_RX_MAX bytes; master may STOP earlier
      HAL_I2C_Slave_Seq_Receive_IT(hi2c, (uint8_t*)i2c_rx_buf, I2C_RX_MAX, I2C_NEXT_FRAME);
    } else {
      // read-type reg: nothing more to receive now
    }
  } else {
    // payload chunk received; update length (HAL gives us I2C_RX_MAX but master may stop sooner)
    // We don't know exact count here; safest is to trust ListenCplt timing.
    // Optionally track hi2c->XferCount to infer bytes received; or accumulate in chunks if split.
    // For simplicity we’ll just set a flag and use total by subtracting XferCount:
    i2c_rx_len = I2C_RX_MAX - hi2c->XferCount;  // safe in F4 HAL
  }
}


void HAL_I2C_SlaveTxCpltCallback(I2C_HandleTypeDef *hi2c)
{
  if (hi2c->Instance == I2C1) {
    // nothing special; wait for STOP to re-arm in ListenCplt
  }
}

void HAL_I2C_ListenCpltCallback(I2C_HandleTypeDef *hi2c)
{
  if (hi2c->Instance != I2C1) return;

  // If this listen sequence was a write-command, execute it now (outside IRQ traffic).
  if (i2c_have_reg && i2c_reg >= 0x80) {
    process_command();
    i2c_reg_valid = 0;
  }

  i2c_have_reg = 0;
  HAL_I2C_EnableListen_IT(hi2c);
}


void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *hi2c)
{
  if (hi2c->Instance == I2C1) {
    i2c_have_reg = 0;
    HAL_I2C_EnableListen_IT(hi2c);
  }
}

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
  MX_USART2_UART_Init();
  MX_I2C1_Init();
  MX_TIM2_Init();
  /* USER CODE BEGIN 2 */
  HAL_TIM_Base_Start(&htim2);
  HAL_I2C_EnableListen_IT(&hi2c1);
  HAL_Delay(1500);
  // keep last good
  uint8_t last_h = 8;
  uint8_t last_t = 8;
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
	  HAL_I2C_DisableListen_IT(&hi2c1);
	  uint8_t ok = 0;
	  for (int attempt = 0; attempt < 3; attempt++) {
		  uint8_t res = DHT_Read_Once();
		  if (res == 0) {
			  last_h = dht_data[0];
			  last_t = dht_data[2];
			  ok = 1;
			  break;
		  }
		  // tiny gap before retry
		  HAL_Delay(50);
	  }

	  // resume I2C
	  HAL_I2C_EnableListen_IT(&hi2c1);

	  // publish to I2C globals (this is what ESP32 reads)
	  g_humidity    = last_h;
	  g_temperature = last_t;


	HAL_Delay(2000);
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

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE3);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 16;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV4;
  RCC_OscInitStruct.PLL.PLLQ = 2;
  RCC_OscInitStruct.PLL.PLLR = 2;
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

/**
  * @brief I2C1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C1_Init(void)
{

  /* USER CODE BEGIN I2C1_Init 0 */

  /* USER CODE END I2C1_Init 0 */

  /* USER CODE BEGIN I2C1_Init 1 */

  /* USER CODE END I2C1_Init 1 */
  hi2c1.Instance = I2C1;
  hi2c1.Init.ClockSpeed = 100000;
  hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1 = 100;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C1_Init 2 */
  HAL_NVIC_SetPriority(I2C1_EV_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(I2C1_EV_IRQn);
  HAL_NVIC_SetPriority(I2C1_ER_IRQn, 5, 1);
  HAL_NVIC_EnableIRQ(I2C1_ER_IRQn);
  /* USER CODE END I2C1_Init 2 */

}

/**
  * @brief TIM2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM2_Init(void)
{

  /* USER CODE BEGIN TIM2_Init 0 */

  /* USER CODE END TIM2_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM2_Init 1 */

  /* USER CODE END TIM2_Init 1 */
  htim2.Instance = TIM2;
  htim2.Init.Prescaler = 83;
  htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim2.Init.Period = 4294967295;
  htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim2) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim2, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM2_Init 2 */

  /* USER CODE END TIM2_Init 2 */

}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{

  /* USER CODE BEGIN USART2_Init 0 */

  /* USER CODE END USART2_Init 0 */

  /* USER CODE BEGIN USART2_Init 1 */

  /* USER CODE END USART2_Init 1 */
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART2_Init 2 */

  /* USER CODE END USART2_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */
  GPIO_InitStruct.Pin = GPIO_PIN_8 | GPIO_PIN_9;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_OD;
  GPIO_InitStruct.Pull = GPIO_NOPULL;      // or GPIO_PULLUP
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF4_I2C1;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);
  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4|LD2_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin : B1_Pin */
  GPIO_InitStruct.Pin = B1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(B1_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : PA4 LD2_Pin */
  GPIO_InitStruct.Pin = GPIO_PIN_4|LD2_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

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
#ifdef USE_FULL_ASSERT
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
