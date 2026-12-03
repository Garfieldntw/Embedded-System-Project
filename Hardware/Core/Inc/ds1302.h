#ifndef DS1302_H
#define DS1302_H

#include "main.h"

#include <stdbool.h>
#include <stdint.h>

#ifndef DS1302_RST_Pin
#define DS1302_RST_GPIO_Port GPIOB
#define DS1302_RST_Pin       GPIO_PIN_0
#endif

#ifndef DS1302_CLK_Pin
#define DS1302_CLK_GPIO_Port GPIOC
#define DS1302_CLK_Pin       GPIO_PIN_1
#endif

#ifndef DS1302_DAT_Pin
#define DS1302_DAT_GPIO_Port GPIOC
#define DS1302_DAT_Pin       GPIO_PIN_0
#endif

void DS1302_Init(TIM_HandleTypeDef *htim_us);
bool DS1302_SetTime(uint8_t hour, uint8_t minute, uint8_t second);
bool DS1302_GetTime(uint8_t *hour, uint8_t *minute, uint8_t *second);

#endif
