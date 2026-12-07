#include "hcsr04.h"

#define HCSR04_ECHO_WAIT_US  5000U
#define HCSR04_ECHO_MAX_US   30000U

static TIM_HandleTypeDef *s_htim = NULL;

static void delay_us(uint32_t us)
{
    uint32_t start = __HAL_TIM_GET_COUNTER(s_htim);
    while ((uint32_t)(__HAL_TIM_GET_COUNTER(s_htim) - start) < us) {
    }
}

void HCSR04_Init(TIM_HandleTypeDef *htim_us)
{
    s_htim = htim_us;
    HAL_GPIO_WritePin(HCSR04_TRIG_GPIO_Port, HCSR04_TRIG_Pin, GPIO_PIN_RESET);
}

bool HCSR04_ReadDistanceCentiCm(uint16_t *distance_centi_cm)
{
    if (s_htim == NULL || distance_centi_cm == NULL) {
        return false;
    }

    HAL_GPIO_WritePin(HCSR04_TRIG_GPIO_Port, HCSR04_TRIG_Pin, GPIO_PIN_RESET);
    delay_us(2U);
    HAL_GPIO_WritePin(HCSR04_TRIG_GPIO_Port, HCSR04_TRIG_Pin, GPIO_PIN_SET);
    delay_us(10U);
    HAL_GPIO_WritePin(HCSR04_TRIG_GPIO_Port, HCSR04_TRIG_Pin, GPIO_PIN_RESET);

    uint32_t wait_start = __HAL_TIM_GET_COUNTER(s_htim);
    while (HAL_GPIO_ReadPin(HCSR04_ECHO_GPIO_Port, HCSR04_ECHO_Pin) == GPIO_PIN_RESET) {
        if ((uint32_t)(__HAL_TIM_GET_COUNTER(s_htim) - wait_start) >= HCSR04_ECHO_WAIT_US) {
            return false;
        }
    }

    uint32_t echo_start = __HAL_TIM_GET_COUNTER(s_htim);
    while (HAL_GPIO_ReadPin(HCSR04_ECHO_GPIO_Port, HCSR04_ECHO_Pin) == GPIO_PIN_SET) {
        if ((uint32_t)(__HAL_TIM_GET_COUNTER(s_htim) - echo_start) >= HCSR04_ECHO_MAX_US) {
            return false;
        }
    }

    uint32_t pulse_us = (uint32_t)(__HAL_TIM_GET_COUNTER(s_htim) - echo_start);
    *distance_centi_cm = (uint16_t)((pulse_us * 100U) / 58U);
    return true;
}

bool HCSR04_ReadDistanceCm(uint16_t *distance_cm)
{
    uint16_t distance_centi_cm;

    if (distance_cm == NULL ||
        !HCSR04_ReadDistanceCentiCm(&distance_centi_cm)) {
        return false;
    }

    *distance_cm = (uint16_t)(distance_centi_cm / 100U);
    return true;
}

bool HCSR04_IsWaterOk(uint16_t max_distance_cm)
{
    uint16_t distance_cm = 0U;
    if (!HCSR04_ReadDistanceCm(&distance_cm)) {
        return false;
    }
    return distance_cm <= max_distance_cm;
}