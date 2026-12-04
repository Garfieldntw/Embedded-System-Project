#include "app_state.h"

#include <stddef.h>

#define DEFAULT_DOSE_HOUR   8U
#define DEFAULT_DOSE_MINUTE 0U
#define ALARM_WINDOW_MS     60000U
#define RESULT_HOLD_MS      2000U

static StationState_t s_state = STATE_IDLE;
static uint32_t s_state_start_ms = 0U;

static DoseSchedule_t s_schedules[APP_MAX_SCHEDULES];
static uint8_t s_schedule_count = 0U;
static bool s_triggered_this_minute = false;
static uint8_t s_last_triggered_hour = 0U;
static uint8_t s_last_triggered_minute = 0U;
static uint8_t s_active_hour = 0U;
static uint8_t s_active_minute = 0U;

static bool s_button_event = false;
static bool s_water_ok = false;
static bool s_water_filling = false;
static bool s_has_dose_event = false;
static DoseEvent_t s_dose_event = {0};

static void enter_state(StationState_t next, uint32_t now_ms)
{
    s_state = next;
    s_state_start_ms = now_ms;
}

static const DoseSchedule_t *find_due_schedule(uint8_t hour, uint8_t minute)
{
    for (uint8_t i = 0U; i < s_schedule_count; i++) {
        if (s_schedules[i].enabled &&
            s_schedules[i].hour == hour &&
            s_schedules[i].minute == minute) {
            return &s_schedules[i];
        }
    }
    return NULL;
}

void AppState_Init(void)
{
    s_state = STATE_IDLE;
    s_state_start_ms = 0U;

    s_schedules[0] = (DoseSchedule_t){
        .hour = DEFAULT_DOSE_HOUR,
        .minute = DEFAULT_DOSE_MINUTE,
        .enabled = true
    };
    s_schedule_count = 1U;
    s_triggered_this_minute = false;
    s_last_triggered_hour = 0U;
    s_last_triggered_minute = 0U;
    s_active_hour = 0U;
    s_active_minute = 0U;

    s_button_event = false;
    s_water_ok = false;
    s_water_filling = false;
    s_has_dose_event = false;
    s_dose_event = (DoseEvent_t){0};
}

void AppState_SetSchedules(const DoseSchedule_t *schedules, uint8_t count)
{
    s_schedule_count = 0U;
    if (schedules == NULL) {
        return;
    }

    for (uint8_t i = 0U; i < count && s_schedule_count < APP_MAX_SCHEDULES; i++) {
        if (schedules[i].hour < 24U && schedules[i].minute < 60U) {
            s_schedules[s_schedule_count] = schedules[i];
            s_schedule_count++;
        }
    }
}

void AppState_SetWaterFilling(bool enable)
{
    s_water_filling = enable && !s_water_ok;
}

void AppState_NotifyButtonEvent(void)
{
    s_button_event = true;
}

void AppState_Update(const StationInputs_t *in, uint32_t now_ms)
{
    if (in == NULL) {
        return;
    }

    s_water_ok = in->water_ok;
    if (s_water_ok) {
        s_water_filling = false;
    }

    const bool button_pressed = s_button_event || in->button_pressed;
    s_button_event = false;

    if (s_triggered_this_minute &&
        (in->hour != s_last_triggered_hour || in->minute != s_last_triggered_minute)) {
        s_triggered_this_minute = false;
    }

    switch (s_state) {
    case STATE_IDLE:
        if (!s_triggered_this_minute) {
            const DoseSchedule_t *due = find_due_schedule(in->hour, in->minute);
            if (due != NULL) {
                s_triggered_this_minute = true;
                s_last_triggered_hour = due->hour;
                s_last_triggered_minute = due->minute;
                s_active_hour = due->hour;
                s_active_minute = due->minute;
                enter_state(STATE_ALARM_DUE, now_ms);
            }
        }
        break;

    case STATE_ALARM_DUE:
        if (button_pressed) {
            s_dose_event = (DoseEvent_t){
                .taken_on_time = true,
                .scheduled_hour = s_active_hour,
                .scheduled_minute = s_active_minute
            };
            s_has_dose_event = true;
            enter_state(STATE_CONFIRMED, now_ms);
        } else if ((uint32_t)(now_ms - s_state_start_ms) >= ALARM_WINDOW_MS) {
            s_dose_event = (DoseEvent_t){
                .taken_on_time = false,
                .scheduled_hour = s_active_hour,
                .scheduled_minute = s_active_minute
            };
            s_has_dose_event = true;
            enter_state(STATE_MISSED, now_ms);
        }
        break;

    case STATE_CONFIRMED:
    case STATE_MISSED:
        if ((uint32_t)(now_ms - s_state_start_ms) >= RESULT_HOLD_MS) {
            enter_state(STATE_IDLE, now_ms);
        }
        break;

    default:
        enter_state(STATE_IDLE, now_ms);
        break;
    }
}

StationState_t AppState_GetState(void)
{
    return s_state;
}

const char *AppState_GetStateString(StationState_t state)
{
    switch (state) {
    case STATE_ALARM_DUE:
        return "ALARM_DUE";
    case STATE_CONFIRMED:
        return "CONFIRMED";
    case STATE_MISSED:
        return "MISSED";
    case STATE_IDLE:
    default:
        return "IDLE";
    }
}

bool AppState_IsRefillNeeded(void)
{
    return !s_water_ok;
}

bool AppState_IsWaterFilling(void)
{
    return s_water_filling;
}

bool AppState_ConsumeDoseEvent(DoseEvent_t *event)
{
    if (!s_has_dose_event) {
        return false;
    }

    s_has_dose_event = false;
    if (event != NULL) {
        *event = s_dose_event;
    }
    return true;
}