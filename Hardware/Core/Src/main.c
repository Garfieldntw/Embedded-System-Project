/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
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
#include "app_protocol.h"
#include "app_state.h"
#include "ds1302.h"
#include "hcsr04.h"
#include <stdio.h>
#include <string.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define CALIBRATE_ULTRASONIC 0 /* Set to 1 to enter calibration mode*/
#define RTC_POLL_MS     500U
#define WATER_OK_MAX_CM  11U /*test max*/
#define WATER_OK_CONFIRMATION_SAMPLES 10U
#define ULTRASONIC_CALIBRATION_INTERVAL_MS 100U
#define ULTRASONIC_FILL_INTERVAL_MS        300U
#define ULTRASONIC_IDLE_INTERVAL_MS        1000U
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
TIM_HandleTypeDef htim2;

UART_HandleTypeDef huart1;
UART_HandleTypeDef huart2;

/* USER CODE BEGIN PV */
static volatile bool button_press_pending = false;

static char esp_cmd[64];
static uint8_t rx1 = 0;
static uint8_t rx1_idx = 0;
static volatile bool esp_cmd_ready = false;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_TIM2_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static void SendLine(UART_HandleTypeDef *huart, const char *message)
{
    HAL_UART_Transmit(huart, (uint8_t *)message, (uint16_t)strlen(message), 100U);
    HAL_UART_Transmit(huart, (uint8_t *)"\r\n", 2U, 100U);
}

static void Debug_SendLine(const char *message)
{
    SendLine(&huart2, message);
}

static bool UpdateWaterOkConfirmation(bool sampleValid, bool sampleWaterOk)
{
    static bool candidateWaterOk = false;
    static uint8_t consecutiveSamples = 0U;
    static bool confirmedWaterOk = false;

    if (!sampleValid) {
        consecutiveSamples = 0U;
        return confirmedWaterOk;
    }

    if (consecutiveSamples == 0U || sampleWaterOk != candidateWaterOk) {
        candidateWaterOk = sampleWaterOk;
        consecutiveSamples = 1U;
    } else if (consecutiveSamples < WATER_OK_CONFIRMATION_SAMPLES) {
        consecutiveSamples++;
    }

    if (consecutiveSamples >= WATER_OK_CONFIRMATION_SAMPLES) {
        confirmedWaterOk = candidateWaterOk;
    }

    return confirmedWaterOk;
}

static void UltrasonicMonitorStep(uint32_t intervalMs, bool reportDistance,
                                  StationInputs_t *inputs)
{
    static uint32_t lastReadMs = 0U;
    static bool hasLastRead = false;
    uint32_t nowMs;

    nowMs = HAL_GetTick();
    if (hasLastRead && (uint32_t)(nowMs - lastReadMs) < intervalMs) {
        return;
    }

    uint16_t distanceCentiCm;
    lastReadMs = nowMs;
    hasLastRead = true;

    if (HCSR04_ReadDistanceCentiCm(&distanceCentiCm)) {
        bool rawWaterOk = (distanceCentiCm <= (WATER_OK_MAX_CM * 100U));
        bool waterOk = UpdateWaterOkConfirmation(true, rawWaterOk);
        if (inputs != NULL) {
            inputs->water_ok = waterOk;
        }
        if (reportDistance) {
            char message[40];
            snprintf(message, sizeof(message), "HC-SR04: %u.%02u cm (water_ok=%u)",
                (unsigned int)(distanceCentiCm / 100U),
                (unsigned int)(distanceCentiCm % 100U), waterOk ? 1U : 0U);
            Debug_SendLine(message);
        }
    } else {
        bool waterOk = UpdateWaterOkConfirmation(false, false);
        if (inputs != NULL) {
            inputs->water_ok = waterOk;
        }
        Debug_SendLine("HC-SR04: no echo");
    }
}

static void Debug_ClearScreen(void)
{
    static const char clearSequence[] = "\x1b[2J\x1b[H";
    HAL_UART_Transmit(&huart2, (uint8_t *)clearSequence,
                      (uint16_t)(sizeof(clearSequence) - 1U), 100U);
}

static void Station_SendLine(const char *message)
{
    SendLine(&huart1, message);
    SendLine(&huart2, message);
}

static uint32_t lastRtcReportMs = 0U;

static void SendRTCTimeReport(void){
  uint8_t hour = 0U;
  uint8_t minute = 0U;
  uint8_t second = 0U;
  char rtcMessage[40];

  if (DS1302_GetTime(&hour, &minute, &second)) {
    snprintf(rtcMessage, sizeof(rtcMessage), "RTC: %02u:%02u:%02u",
        (unsigned int)hour, (unsigned int)minute, (unsigned int)second);
  } else {
    snprintf(rtcMessage, sizeof(rtcMessage), "RTC: invalid/read error");
  }
  Debug_SendLine(rtcMessage);
}

static void SendStatusSnapshot(const StationInputs_t *inputs)
{
    char message[40];

    if (AppProtocol_FormatState(message, sizeof(message), AppState_GetState()) > 0) {
        Station_SendLine(message);
    }
    if (AppProtocol_FormatWater(message, sizeof(message), inputs->water_ok) > 0) {
        Station_SendLine(message);
    }
    if (AppProtocol_FormatFill(message, sizeof(message), AppState_IsWaterFilling()) > 0) {
        Station_SendLine(message);
    }
}

static bool TakeButtonPressEvent(void)
{
    uint32_t previousInterruptState = __get_PRIMASK();
    __disable_irq();

    bool pressed = button_press_pending;
    button_press_pending = false;

    if (previousInterruptState == 0U) {
        __enable_irq();
    }

    return pressed;
}

static void ProcessApplication(StationInputs_t *inputs)
{
    static StationState_t lastReportedState = STATE_IDLE;
    static int8_t lastWaterOk = -1;
    static bool lastWaterFilling = false;
    StationState_t currentState;
    DoseEvent_t doseEvent;
    char message[80];

    if (esp_cmd_ready) {
        char line[sizeof(esp_cmd)];
        memcpy(line, esp_cmd, sizeof(line));
        esp_cmd_ready = false;

        bool syncRequested = false;
        bool lineAccepted = AppProtocol_ProcessLine(line, inputs, &syncRequested);
        bool timeCommand = strncmp(line, "TIME|", 5U) == 0;
        bool scheduleCommand = strncmp(line, "SCHED|", 6U) == 0;

        if (timeCommand) {
            if (!lineAccepted) {
                Station_SendLine("NACK|TIME|INVALID");
            } else if (!DS1302_SetTime(inputs->hour, inputs->minute, inputs->second)) {
                Station_SendLine("NACK|TIME|RTC_WRITE_FAILED");
            } else {
                snprintf(message, sizeof(message), "ACK|TIME|%02u:%02u:%02u",
                         (unsigned int)inputs->hour,
                         (unsigned int)inputs->minute,
                         (unsigned int)inputs->second);
                Station_SendLine(message);
            }
        } else if (scheduleCommand) {
            if (lineAccepted) {
                snprintf(message, sizeof(message), "ACK|SCHED|UPDATED|%s",
                         line + 6U);
                Debug_SendLine(message);
                SendLine(&huart1, "ACK|SCHED|UPDATED");
            } else {
                Station_SendLine("NACK|SCHED|INVALID");
            }
        }

        if (lineAccepted && syncRequested) {
            SendStatusSnapshot(inputs);
        }
    }

  static uint32_t lastRtcPollMs = 0U;
  uint32_t nowMs = HAL_GetTick();
  if ((nowMs - lastRtcPollMs) >= RTC_POLL_MS) {
      lastRtcPollMs = nowMs;
      DS1302_GetTime(&inputs->hour, &inputs->minute, &inputs->second);
  }

    if (TakeButtonPressEvent()) {
        Station_SendLine("BUTTON|PRESSED");
        AppState_NotifyButtonEvent();
    }

    AppState_Update(inputs, HAL_GetTick());

    currentState = AppState_GetState();
    if (currentState != lastReportedState) {
        if (AppProtocol_FormatState(message, sizeof(message), currentState) > 0) {
            Station_SendLine(message);
        }
        lastReportedState = currentState;
    }

    if (AppState_ConsumeDoseEvent(&doseEvent)) {
        if (AppProtocol_FormatDose(message, sizeof(message), &doseEvent) > 0) {
            Station_SendLine(message);
        }
    }

    if ((int8_t)inputs->water_ok != lastWaterOk) {
        if (AppProtocol_FormatWater(message, sizeof(message), inputs->water_ok) > 0) {
            Station_SendLine(message);
        }
        lastWaterOk = (int8_t)inputs->water_ok;
    }

    bool waterFilling = AppState_IsWaterFilling();
    if (waterFilling != lastWaterFilling) {
        if (AppProtocol_FormatFill(message, sizeof(message), waterFilling) > 0) {
            Station_SendLine(message);
        }
        lastWaterFilling = waterFilling;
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
  Debug_ClearScreen();
#if !CALIBRATE_ULTRASONIC
  MX_USART1_UART_Init();
#endif
  MX_TIM2_Init();
  /* USER CODE BEGIN 2 */
  HAL_TIM_Base_Start(&htim2);
  HCSR04_Init(&htim2);
#if !CALIBRATE_ULTRASONIC
  DS1302_Init(&htim2);
  SendRTCTimeReport();
  AppState_Init();
  HAL_UART_Receive_IT(&huart1, &rx1, 1);
  StationInputs_t inputs = {
      .hour = 8,
      .minute = 0,
      .second = 0,
      .water_ok = false,
      .button_pressed = false
  };
  static uint32_t lastBeepMs = 0U;

  DS1302_GetTime(&inputs.hour, &inputs.minute, &inputs.second);
  Station_SendLine("GET|TIME");
  HAL_Delay(200U);
  Station_SendLine("GET|SCHED");
#endif
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */

#if CALIBRATE_ULTRASONIC
    UltrasonicMonitorStep(ULTRASONIC_CALIBRATION_INTERVAL_MS, true, NULL);
#else
    // if ((uint32_t)(HAL_GetTick() - lastRtcReportMs) >= 1000U) {
    //   lastRtcReportMs = HAL_GetTick();
    //   SendRTCTimeReport();
    // }
    ProcessApplication(&inputs);
    bool waterFilling = AppState_IsWaterFilling();
    UltrasonicMonitorStep(
        waterFilling ? ULTRASONIC_FILL_INTERVAL_MS : ULTRASONIC_IDLE_INTERVAL_MS,
        waterFilling, &inputs);

    bool alarmDue = (AppState_GetState() == STATE_ALARM_DUE);

    HAL_GPIO_WritePin(ALARM_LED_GPIO_Port, ALARM_LED_Pin,alarmDue ? GPIO_PIN_SET : GPIO_PIN_RESET);

    if(alarmDue){
      if((uint32_t)(HAL_GetTick() - lastBeepMs) >= 800U){
        HAL_GPIO_TogglePin(BUZZER_GPIO_Port, BUZZER_Pin);
        lastBeepMs = HAL_GetTick();
      }
    }else{
      HAL_GPIO_WritePin(BUZZER_GPIO_Port, BUZZER_Pin, GPIO_PIN_RESET);
    }
    
    HAL_GPIO_WritePin(WATER_PUMP_GPIO_Port, WATER_PUMP_Pin,
        waterFilling ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin,
        waterFilling ? GPIO_PIN_SET : GPIO_PIN_RESET);
#endif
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
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_BYPASS;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV4;
  RCC_OscInitStruct.PLL.PLLQ = 4;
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
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 9600;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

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

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, DS1302_DAT_Pin|DS1302_CLK_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOA, HCSR04_TRIG_Pin|LD2_Pin|BUZZER_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOB, DS1302_RST_Pin|WATER_PUMP_Pin|ALARM_LED_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin : B1_Pin */
  GPIO_InitStruct.Pin = B1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(B1_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : DS1302_DAT_Pin DS1302_CLK_Pin */
  GPIO_InitStruct.Pin = DS1302_DAT_Pin|DS1302_CLK_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pins : HCSR04_TRIG_Pin LD2_Pin BUZZER_Pin */
  GPIO_InitStruct.Pin = HCSR04_TRIG_Pin|LD2_Pin|BUZZER_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : HCSR04_ECHO_Pin */
  GPIO_InitStruct.Pin = HCSR04_ECHO_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(HCSR04_ECHO_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : DS1302_RST_Pin WATER_PUMP_Pin ALARM_LED_Pin */
  GPIO_InitStruct.Pin = DS1302_RST_Pin|WATER_PUMP_Pin|ALARM_LED_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* EXTI interrupt init*/
  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */
static uint32_t lastButtonPress = 0;

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == GPIO_PIN_13) {
        uint32_t now = HAL_GetTick();

        if ((now - lastButtonPress) > 50) {
            button_press_pending = true;
            lastButtonPress = now;
        }
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1) {
        if (!esp_cmd_ready) {
            if (rx1 == '\r' || rx1 == '\n') {
                if (rx1_idx > 0) {
                    esp_cmd[rx1_idx] = '\0';
                    rx1_idx = 0;
                    esp_cmd_ready = true;
                }
            } else if (rx1_idx < sizeof(esp_cmd) - 1) {
                esp_cmd[rx1_idx] = (char)rx1;
                rx1_idx++;
            }
        }
        HAL_UART_Receive_IT(&huart1, &rx1, 1);
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1) {
        rx1_idx = 0;
        HAL_UART_Receive_IT(&huart1, &rx1, 1);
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
