# STM32 ↔ ESP32-S3 (NodeMCU) (`USART1`) Serial Protocol

- **Interface:** `USART1` (`PA9` TX / `PA10` RX on STM32 ↔ GPIO5 RX / GPIO4 TX on ESP32-S3 (NodeMCU))
- **Serial settings:** `9600` baud, 8 data bits, no parity, 1 stop bit (`8N1`)
- **Framing:** Plain ASCII text, one command per line terminated by `\n` (`\r\n` accepted on receive)
- **Field separator:** `|`

---

## 1. STM32 → ESP32-S3 (NodeMCU) (Status & Events)

Status and event lines are sent when values change or in response to `SYNC`. Command `ACK`/`NACK` responses are sent to the ESP32 and mirrored on STM32 USART2 debug output.

| Message | Values | Meaning | Maps to Firebase (`STATION_01`) |
| --- | --- | --- | --- |
| `STATE\|<state>` | `IDLE`, `ALARM_DUE`, `CONFIRMED`, `MISSED` | Current station state | `devices/STATION_01/alarm_state` |
| `WATER\|<0\|1>` | `0` = low, `1` = OK | Ultrasonic water level status | `devices/STATION_01/water_ok` |
| `FILL\|<0\|1>` | `0` = idle, `1` = filling | Pump/fill state (auto-resets to `0` when `water_ok` becomes `1`) | `devices/STATION_01/water_filling` |
| `DOSE\|<status>\|<HH:MM>` | `TAKEN_ON_TIME` or `MISSED`, 24h time | Dose outcome for that scheduled slot (ESP32-S3 (NodeMCU) adds `date` & `actual_timestamp`) | `dose_logs/STATION_01/<id>` |
| `GET\|TIME` | Literal | One-time request for current NTP time when the STM32 starts or resets | — |
| `GET\|SCHED` | Literal | One-time request for the current schedule when the STM32 starts or resets | — |
| `ACK\|TIME\|<HH:MM:SS>` | Time accepted and written to RTC | Confirms successful time sync; also printed on STM32 USART2 debug output | — |
| `ACK\|SCHED\|UPDATED` | Schedule accepted | Confirms the STM32 replaced its active schedules; USART2 debug output appends the accepted times as `ACK\|SCHED\|UPDATED\|<list>` | — |
| `NACK\|TIME\|<reason>` | `INVALID` or `RTC_WRITE_FAILED` | Time sync was rejected or failed | — |
| `NACK\|SCHED\|INVALID` | Invalid schedule payload | Schedule was not changed | — |

### Examples (STM32 → ESP32-S3 (NodeMCU))
```text
STATE|ALARM_DUE
DOSE|TAKEN_ON_TIME|08:00
STATE|CONFIRMED
STATE|IDLE
WATER|0
FILL|1
WATER|1
FILL|0
ACK|TIME|19:59:42
ACK|SCHED|UPDATED
NACK|SCHED|INVALID
GET|TIME
GET|SCHED
```

---

## 2. ESP32-S3 (NodeMCU) → STM32 (Commands & Sync)

Sent by the ESP32-S3 (NodeMCU) when Firebase schedules/commands change or on reconnect.

| Message | Format | Meaning |
| --- | --- | --- |
| `FILL\|<0\|1>` | `FILL\|1` or `FILL\|0` | Enable or cancel water filling (ignored if `water_ok` is already `1`) |
| `SCHED\|<list>` | Comma-separated `HH:MM` (max 8), or `SCHED\|NONE` | Replaces active enabled dose schedules on the STM32; replies `ACK\|SCHED\|UPDATED` when accepted and prints the received line on USART2 |
| `TIME\|<HH:MM:SS>` | 24h `HH:MM:SS` (e.g., `TIME\|08:00:42`) | Sets/syncs current time, including seconds (e.g., from NTP or for testing). Replies `ACK\|TIME\|<HH:MM:SS>` when set. Legacy `TIME\|HH:MM` is also accepted and sets seconds to `00`. |
| `SYNC` | Literal `SYNC` | Requests STM32 to re-send current `STATE`, `WATER`, and `FILL` lines |

`TIME|...` and `SCHED|...` are returned in response to `GET|TIME` and `GET|SCHED`. The STM32 sends both requests once at startup/reset, 200 ms apart; it does not poll or retry. The ESP32-S3 defers the time reply until NTP is valid and retains the schedule request while Firebase is unavailable.

The STM32 sends `ACK|SCHED|UPDATED` to the ESP32. Its USART2 debug output includes the accepted list on the same line, for example `ACK|SCHED|UPDATED|20:00,23:36` (or `ACK|SCHED|UPDATED|NONE` when no schedules are configured).

### Examples (ESP32-S3 (NodeMCU) → STM32)
```text
SCHED|08:00,20:00
SCHED|NONE
FILL|1
FILL|0
TIME|19:59:42
SYNC
```

---

## 3. Notes for ESP32-S3 (NodeMCU) & Web Dashboard Alignment
- **Schedules:** Send only `enabled == true` schedules from `schedules/STATION_01` in `SCHED|...`. When all schedules are disabled or deleted, send `SCHED|NONE`.
- **Water filling:** Dashboard writes `devices/STATION_01/water_filling = true`. ESP32-S3 (NodeMCU) forwards `FILL|1` to STM32. When HC-SR04 detects `water_ok == true`, STM32 stops filling and sends `WATER|1` followed by `FILL|0` so ESP32-S3 (NodeMCU) updates Firebase back to `water_filling: false`.
- **Dose timestamps:** STM32 does not track calendar dates (`YYYY-MM-DD`); ESP32-S3 (NodeMCU) attaches `date` and `actual_timestamp` (ISO 8601) when writing `DOSE|...` to `dose_logs/STATION_01`.
