# Nucleo-F411RE Pin Plan & CubeMX Setup

Based on [Hardware.ioc](../Hardware/Hardware.ioc) (`STM32F411RETx`, `84 MHz` system & timer clocks).

---

## 1. Reserved / Already Configured Pins (Do Not Change)

| Pin | Arduino Header | Function | Notes |
| --- | --- | --- | --- |
| `PA2` / `PA3` | — | `USART2` TX / RX | ST-LINK VCP debug (`115200`) |
| `PA9` / `PA10` | `D8` / `D2` | `USART1` TX / RX | ESP32-S3 (NodeMCU): GPIO5 RX / GPIO4 TX (`9600`) |
| `PA5` | `D13` | `LD2` | Refill-needed LED |
| `PC13` | — | `B1` (`EXTI13`) | Dose confirmation button |
| `PA13` / `PA14` / `PB3` | — | `SWDIO` / `SWCLK` / `SWO` | ST-LINK programmer/debugger |

---

## 2. New Pins to Add in CubeMX (`Hardware.ioc`)

### HC-SR04 Ultrasonic Sensor (`CN8`)
| Signal | STM32 Pin | Arduino Header | CubeMX Mode | Label |
| --- | --- | --- | --- | --- |
| `TRIG` | `PA0` | `A0` | `GPIO_Output` (Low) | `HCSR04_TRIG` |
| `ECHO` | `PA1` | `A1` | `GPIO_Input` (No pull) | `HCSR04_ECHO` |

> **5V safety:** On the STM32F411RE, `PA1` is a 5V-tolerant (`FT`) pin when used as a digital input. The IOC configures it as `GPIO_Input` with no pull, so a standard HC-SR04 `ECHO` output can connect directly. Keep `PA1` in digital-input mode; do not configure it as an analog input while it may receive 5V. See the [STM32F411RE datasheet](https://www.st.com/resource/en/datasheet/stm32f411re.pdf).

### DS1302 RTC Module (`CN8`)
| Signal | STM32 Pin | Arduino Header | CubeMX Mode | Label |
| --- | --- | --- | --- | --- |
| `RST` (`CE`) | `PB0` | `A3` | `GPIO_Output` (Low) | `DS1302_RST` |
| `CLK` (`SCLK`) | `PC1` | `A4` | `GPIO_Output` (Low) | `DS1302_CLK` |
| `DAT` (`I/O`) | `PC0` | `A5` | `GPIO_Output` (Low) | `DS1302_DAT` |

> Power DS1302 from `3.3 V` on the Nucleo so logic levels match STM32 directly.

### Actuators (`CN9`)
| Signal | STM32 Pin | Arduino Header | CubeMX Mode | Label |
| --- | --- | --- | --- | --- |
| Active Buzzer | `PA8` | `D7` | `GPIO_Output` (Low) | `BUZZER` |
| Water Pump / Filling LED | `PB10` | `D6` | `GPIO_Output` (Low) | `WATER_PUMP` |

### ESP32-S3 Alarm Indicator

Connect STM32 `PB4` (`ALARM_LED`, Nucleo Arduino `D5`) to ESP32-S3 `GPIO17`, and connect the boards' grounds together. On the YD-ESP32-23, the onboard RGB LED is driven on `GPIO48`. Both boards use 3.3 V logic; do not connect 5 V to the ESP32 GPIO. If the LED still does not respond, check whether the board's `RGB` solder jumper is open before changing hardware.

---

## 3. Timer Setup in CubeMX (1 MHz Microsecond Counter)

Both `ds1302.c` and `hcsr04.c` share **one** 1 µs timer (`TIM2`):

1. In CubeMX → **Timers → `TIM2`**:
   - **Clock Source:** `Internal Clock` (APB1 Timer clock = `84 MHz` in `Hardware.ioc`)
   - **Prescaler:** `84 - 1` (`83`) → `1 MHz` (`1 tick = 1 µs`)
   - **Counter Mode:** `Up`
   - **Counter Period (`ARR`):** `4294967295` (`0xFFFFFFFF`, 32-bit max)
2. Generate code (`Ctrl+S`), then in `main.c` (`USER CODE BEGIN 2`) start it once:
   ```c
   HAL_TIM_Base_Start(&htim2);
   DS1302_Init(&htim2);
   HCSR04_Init(&htim2);
   ```
