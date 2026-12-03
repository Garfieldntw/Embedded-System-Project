#include "app_state.h"

#include <stddef.h>

#define DOSE_HOUR 8U
#define DOSE_MINUTE 0U
#define ALARM_WINDOW_MS 60000U
#define RESULT_HOLD_MS 2000U

static StationState_t s_state = STATE_IDLE;
static uint32_t s_state_start_ms = 0U;
static bool s_triggered_this_minute = false;
static bool s_button_event = false;
static bool s_water_ok = false;
static bool s_has_dose_event = false;
static bool s_dose_taken_on_time = false;

static void enter_state(StationState_t next, uint32_t now_ms)
{
    s_state = next;
    s_state_start_ms = now_ms;
}

void AppState_Init(void)
{
    s_state = STATE_IDLE;
    s_state_start_ms = 0U;
    s_triggered_this_minute = false;
    s_button_event = false;
    s_water_ok = false;
    s_has_dose_event = false;
    s_dose_taken_on_time = false;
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

    const bool button_pressed = s_button_event || in->button_pressed;
    s_button_event = false;

    if (in->hour != DOSE_HOUR || in->minute != DOSE_MINUTE) {
        s_triggered_this_minute = false;
    }

    switch (s_state) {
    case STATE_IDLE:
        if (!s_triggered_this_minute &&
            in->hour == DOSE_HOUR &&
            in->minute == DOSE_MINUTE) {
            s_triggered_this_minute = true;
            enter_state(STATE_ALARM_DUE, now_ms);
        }
        break;

    case STATE_ALARM_DUE:
        if (button_pressed) {
            s_dose_taken_on_time = true;
            s_has_dose_event = true;
            enter_state(STATE_CONFIRMED, now_ms);
        } else if ((uint32_t)(now_ms - s_state_start_ms) >= ALARM_WINDOW_MS) {
            s_dose_taken_on_time = false;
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

bool AppState_ConsumeDoseEvent(bool *taken_on_time)
{
    if (!s_has_dose_event) {
        return false;
    }

    s_has_dose_event = false;
    if (taken_on_time != NULL) {
        *taken_on_time = s_dose_taken_on_time;
    }
    return true;
}