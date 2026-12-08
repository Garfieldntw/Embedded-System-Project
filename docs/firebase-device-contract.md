# ESP32-S3 (NodeMCU) ↔ Firebase Realtime Database Contract

**Device ID:** `STATION_01`  
**Database URL:** `https://smart-pill-58c31-default-rtdb.asia-southeast1.firebasedatabase.app`  
**UART Settings:** `9600` baud, newline-terminated (`\n`), pipe-delimited (`|`) (see `docs/uart-protocol.md`).

---

## 1. Upstream: STM32 → ESP32-S3 (NodeMCU) → Firebase

| STM32 UART Message | Firebase Path | Payload / Value | Notes |
| :--- | :--- | :--- | :--- |
| `STATE\|<state>` | `devices/STATION_01/alarm_state` | `"IDLE"` \| `"ALARM_DUE"` \| `"CONFIRMED"` \| `"MISSED"` | Overwrite string value |
| `WATER\|<0\|1>` | `devices/STATION_01/water_ok` | `false` (0) / `true` (1) | Store as boolean |
| `FILL\|<0\|1>` | `devices/STATION_01/water_filling` | `false` (0) / `true` (1) | Store as boolean (device status only) |
| `DOSE\|<status>\|<HH:MM>` | `dose_logs/STATION_01` (push) | `{ date, scheduled_time, actual_timestamp, status }` | See Dose Log Rules below |
| *(Timer every ~30 s)* | `devices/STATION_01` (update) | `{ status: "ONLINE", last_seen: "<ISO-8601>" }` | Heartbeat sent by ESP32-S3 (NodeMCU) |

### Critical Upstream Rules
1. **Heartbeat (Required every ~30 s):** STM32 only transmits UART messages on state changes. ESP32-S3 (NodeMCU) **must** send a periodic heartbeat updating `status: "ONLINE"` and `last_seen` (ISO-8601 timestamp, e.g., `"2026-12-04T15:30:00+07:00"`) every ~30 seconds so the web dashboard does not mark the device `OFFLINE` while idle (dashboard stale timeout ≈ 120 s).
2. **Timezone (UTC+7 Bangkok):** Configure NTP on ESP32-S3 (NodeMCU) with offset `+7 * 3600` seconds (`UTC+7`).
   * `TIME|HH:MM:SS` sent to STM32 must be Bangkok local time and include seconds.
   * `date` in `dose_logs` must be Bangkok local date (`YYYY-MM-DD`), **not** UTC date.
3. **Dose Log Format (`DOSE|<status>|<HH:MM>`):**
   * `status`: `"TAKEN_ON_TIME"` or `"MISSED"`
   * `scheduled_time`: `"HH:MM"` from UART message
   * `date`: `"YYYY-MM-DD"` (UTC+7)
   * `actual_timestamp`:
     * If `status == "TAKEN_ON_TIME"`: current ISO-8601 timestamp (e.g., `"2026-12-04T08:01:15+07:00"`).
     * If `status == "MISSED"`: **empty string `""`** (do NOT write current timestamp, otherwise missed doses appear taken).

---

## 2. Downstream: Firebase → ESP32-S3 (NodeMCU) → STM32

| Firebase Trigger / Path | Action on ESP32-S3 (NodeMCU) | UART Sent to STM32 |
| :--- | :--- | :--- |
| ESP32-S3 boot | Sync NTP time (UTC+7), read `schedules/STATION_01`, then request state | 1. `TIME\|HH:MM:SS`<br>2. `SCHED\|08:00,20:00` (or `SCHED\|NONE`)<br>3. `SYNC` |
| STM32 startup/reset request (`GET\|TIME`) | Return current NTP time; defer the reply until NTP is valid | `TIME\|HH:MM:SS` |
| STM32 startup/reset request (`GET\|SCHED`) | Force-read the current Firebase schedule, even if it has not changed; defer and retry the Firebase read if it is unavailable | `SCHED\|...` |
| Change under `schedules/STATION_01` | Filter `enabled == true`, sort ascending (`HH:MM`), cap at max 8 items | `SCHED\|08:00,20:00` (or `SCHED\|NONE` if 0 enabled or the Firebase node was deleted) |
| `commands/STATION_01/fill` becomes `true` | Trigger water fill on STM32, then immediately reset `commands/STATION_01/fill` to `false` | `FILL\|1` |

### Critical Downstream Rules
* **Max 8 Schedules:** STM32 rejects the entire `SCHED|` line if more than 8 times are sent. ESP32-S3 (NodeMCU) should defensively cap at 8 enabled times even though the web service also enforces this limit.
* **Startup recovery:** The STM32 sends `GET|TIME` and `GET|SCHED` once when it starts or resets. The ESP32-S3 defers the time reply until NTP is valid, resends the latest schedule even when unchanged, and retains that request while Firebase is unavailable; STM32 does not poll or retry.
* **Command vs Status Separation:** Never listen to `devices/STATION_01/water_filling` as a command. Only listen to `commands/STATION_01/fill`, send `FILL|1` to STM32, and reset `commands/STATION_01/fill` back to `false`.