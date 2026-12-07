#ifndef HCSR04_H
#define HCSR04_H

#include "main.h"

#include <stdbool.h>
#include <stdint.h>

#ifndef HCSR04_TRIG_Pin
#define HCSR04_TRIG_GPIO_Port GPIOA
#define HCSR04_TRIG_Pin       GPIO_PIN_0
#endif

#ifndef HCSR04_ECHO_Pin
#define HCSR04_ECHO_GPIO_Port GPIOA
#define HCSR04_ECHO_Pin       GPIO_PIN_1
#endif

void HCSR04_Init(TIM_HandleTypeDef *htim_us);
bool HCSR04_ReadDistanceCentiCm(uint16_t *distance_centi_cm);
bool HCSR04_ReadDistanceCm(uint16_t *distance_cm);
bool HCSR04_IsWaterOk(uint16_t max_distance_cm);

#endif