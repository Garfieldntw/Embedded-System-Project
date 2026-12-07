#include "ds1302.h"

#define DS1302_REG_SEC_W   0x80U
#define DS1302_REG_SEC_R   0x81U
#define DS1302_REG_MIN_W   0x82U
#define DS1302_REG_MIN_R   0x83U
#define DS1302_REG_HOUR_W  0x84U
#define DS1302_REG_HOUR_R  0x85U
#define DS1302_REG_WP_W    0x8EU

static TIM_HandleTypeDef *s_htim = NULL;

static void delay_us(uint32_t us)
{
    uint32_t start = __HAL_TIM_GET_COUNTER(s_htim);
    while ((uint32_t)(__HAL_TIM_GET_COUNTER(s_htim) - start) < us) {
    }
}

static uint8_t dec_to_bcd(uint8_t val)
{
    return (uint8_t)(((val / 10U) << 4) | (val % 10U));
}

static uint8_t bcd_to_dec(uint8_t bcd)
{
    return (uint8_t)(((bcd >> 4) * 10U) + (bcd & 0x0FU));
}

static void dat_set_output(void)
{
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = DS1302_DAT_Pin;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(DS1302_DAT_GPIO_Port, &gpio);
}

static void dat_set_input(void)
{
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = DS1302_DAT_Pin;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(DS1302_DAT_GPIO_Port, &gpio);
}

static void write_byte(uint8_t byte, bool release_bus)
{
    dat_set_output();
    for (uint8_t i = 0U; i < 8U; i++) {
        HAL_GPIO_WritePin(DS1302_DAT_GPIO_Port, DS1302_DAT_Pin,
                          ((byte >> i) & 0x01U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
        delay_us(2U);
        HAL_GPIO_WritePin(DS1302_CLK_GPIO_Port, DS1302_CLK_Pin, GPIO_PIN_SET);
        delay_us(2U);
        if (release_bus && i == 7U) {
            dat_set_input();
        }
        HAL_GPIO_WritePin(DS1302_CLK_GPIO_Port, DS1302_CLK_Pin, GPIO_PIN_RESET);
    }
}

static uint8_t read_byte(void)
{
    uint8_t val = 0U;

    for (uint8_t i = 0U; i < 8U; i++) {
        delay_us(2U);
        if (HAL_GPIO_ReadPin(DS1302_DAT_GPIO_Port, DS1302_DAT_Pin) == GPIO_PIN_SET) {
            val |= (uint8_t)(1U << i);
        }
        HAL_GPIO_WritePin(DS1302_CLK_GPIO_Port, DS1302_CLK_Pin, GPIO_PIN_SET);
        delay_us(2U);
        HAL_GPIO_WritePin(DS1302_CLK_GPIO_Port, DS1302_CLK_Pin, GPIO_PIN_RESET);
    }
    return val;
}

static void write_reg(uint8_t cmd, uint8_t data)
{
    HAL_GPIO_WritePin(DS1302_RST_GPIO_Port, DS1302_RST_Pin, GPIO_PIN_SET);
    delay_us(2U);
    write_byte(cmd, false);
    write_byte(data, false);
    HAL_GPIO_WritePin(DS1302_RST_GPIO_Port, DS1302_RST_Pin, GPIO_PIN_RESET);
    delay_us(2U);
}

static uint8_t read_reg(uint8_t cmd)
{
    uint8_t val;

    HAL_GPIO_WritePin(DS1302_RST_GPIO_Port, DS1302_RST_Pin, GPIO_PIN_SET);
    delay_us(2U);
    write_byte(cmd, true);
    val = read_byte();
    HAL_GPIO_WritePin(DS1302_RST_GPIO_Port, DS1302_RST_Pin, GPIO_PIN_RESET);
    delay_us(2U);
    return val;
}

void DS1302_Init(TIM_HandleTypeDef *htim_us)
{
    s_htim = htim_us;
    HAL_GPIO_WritePin(DS1302_RST_GPIO_Port, DS1302_RST_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(DS1302_CLK_GPIO_Port, DS1302_CLK_Pin, GPIO_PIN_RESET);
}

bool DS1302_SetTime(uint8_t hour, uint8_t minute, uint8_t second)
{
    if (s_htim == NULL || hour >= 24U || minute >= 60U || second >= 60U) {
        return false;
    }

    write_reg(DS1302_REG_WP_W, 0x00U);
    write_reg(DS1302_REG_SEC_W, dec_to_bcd(second) & 0x7FU);
    write_reg(DS1302_REG_MIN_W, dec_to_bcd(minute));
    write_reg(DS1302_REG_HOUR_W, dec_to_bcd(hour) & 0x3FU);
    write_reg(DS1302_REG_WP_W, 0x80U);
    return true;
}

bool DS1302_GetTime(uint8_t *hour, uint8_t *minute, uint8_t *second)
{
    if (s_htim == NULL) {
        return false;
    }

    uint8_t sec = bcd_to_dec(read_reg(DS1302_REG_SEC_R) & 0x7FU);
    uint8_t min = bcd_to_dec(read_reg(DS1302_REG_MIN_R) & 0x7FU);
    uint8_t hr  = bcd_to_dec(read_reg(DS1302_REG_HOUR_R) & 0x3FU);

    if (hr >= 24U || min >= 60U || sec >= 60U) {
        return false;
    }

    if (hour != NULL) {
        *hour = hr;
    }
    if (minute != NULL) {
        *minute = min;
    }
    if (second != NULL) {
        *second = sec;
    }
    return true;
}
