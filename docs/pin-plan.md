# Nucleo-F411RE Pin Plan & CubeMX Setup

Based on [Hardware.ioc](../Hardware/Hardware.ioc) (`STM32F411RETx`, `84 MHz` system & timer clocks).

---

## 1. Reserved / Already Configured Pins (Do Not Change)

| Pin | Arduino Header | Function | Notes |
| --- | --- | --- | --- |
| `PA2` / `PA3` | — | `USART2` TX / RX | ST-LINK VCP debug (`115200`) |
| `PA9` / `PA10` | `D8` / `D2` | `USART1` TX / RX | NodeMCU ESP8266 (`115200`) |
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

> **Important (5V safety):** HC-SR04 outputs `5 V` on `ECHO`, and `PA1` is **not** 5V-tolerant. Use a simple resistor voltage divider on `ECHO` (`1 kΩ` from `ECHO` to `PA1`, `2 kΩ` from `PA1` to `GND` → `~3.3 V`).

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
