# Smart Pill Reminder & Water Station (IoT Embedded Project)

An IoT-enabled medication adherence and hydration station built with an **STM32 Nucleo** microcontroller, **NodeMCU (ESP8266)** Wi-Fi bridge, cloud backend (**NETPIE / Firebase**), and a real-time web dashboard.

Developed for the **Embedded Systems / IoT Lab (Fall 2026)**.

---

## System Architecture

```text
+-------------------+       UART (115200)       +-------------------+      Wi-Fi / MQTT      +-------------------+
|   STM32 Nucleo    | <=====================> |  NodeMCU ESP8266  | <====================> |  Cloud (NETPIE /  |
| (Edge Controller) |   PA9/PA10 <-> D7/D8    |   (Wi-Fi Bridge)  |                        |     Firebase)     |
+-------------------+                         +-------------------+                        +-------------------+
   |      |      |                                                                                   ^
   |      |      +---> Active Buzzer + Status LEDs (`alarm_due`, `water_filling`)                    |
   |      +----------> HC-SR04 Ultrasonic Sensor (Water Level / Cup Detection)                       v
   +-----------------> DS1302 RTC Module (Offline-Safe Timekeeping)                        +-------------------+
   +-----------------> Tactile Push Button (Dose Confirmation)                             |   Web Dashboard   |
                                                                                           | (Schedule & Logs) |
                                                                                           +-------------------+
```

## Hardware Components
* **Microcontroller:** STMicroelectronics STM32 Nucleo
* **Wi-Fi Module:** NodeMCU (ESP8266) via `EspSoftwareSerial`
* **Sensors & Actuators:**
  1. **DS1302 Real-Time Clock (RTC):** Tracks local time independently of network connectivity.
  2. **HC-SR04 Ultrasonic Sensor:** Measures water level / cup presence before dispensing.
  3. **Active Buzzer & Indicator LEDs:** Provides audio-visual medication alerts and simulated water pump status (`water_filling`).
  4. **Tactile Button:** Confirms medication intake and logs the timestamp to the cloud.

## Team Roles
* **Embedded Firmware (2 Members):** STM32 peripheral drivers, DS1302/HC-SR04 state machine, and `USART1` $\leftrightarrow$ NodeMCU communication.
* **Cloud & Web (2 Members):** Cloud database/MQTT integration, schedule syncing, and live adherence dashboard.