#ifndef APP_STATE_H
#define APP_STATE_H

#include <stdbool.h>
#include <stdint.h>

#define APP_MAX_SCHEDULES 8U

typedef enum {
    STATE_IDLE = 0,
    STATE_ALARM_DUE,
    STATE_CONFIRMED,
    STATE_MISSED
} StationState_t;

typedef struct {
    uint8_t hour;
    uint8_t minute;
    bool enabled;
} DoseSchedule_t;

typedef struct {
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
    bool water_ok;
    bool button_pressed;
} StationInputs_t;

typedef struct {
    bool taken_on_time;
    uint8_t scheduled_hour;
    uint8_t scheduled_minute;
} DoseEvent_t;

void AppState_Init(void);
void AppState_SetSchedules(const DoseSchedule_t *schedules, uint8_t count);
void AppState_SetWaterFilling(bool enable);
void AppState_NotifyButtonEvent(void);
void AppState_Update(const StationInputs_t *in, uint32_t now_ms);

StationState_t AppState_GetState(void);
const char *AppState_GetStateString(StationState_t state);
bool AppState_IsRefillNeeded(void);
bool AppState_IsWaterFilling(void);
bool AppState_ConsumeDoseEvent(DoseEvent_t *event);

#endif