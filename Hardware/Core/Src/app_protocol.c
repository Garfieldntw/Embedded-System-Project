#include "app_protocol.h"

#include <stdio.h>
#include <string.h>

static bool parse_hhmm(const char *s, uint8_t *hour, uint8_t *minute)
{
    if (s[0] < '0' || s[0] > '9' ||
        s[1] < '0' || s[1] > '9' ||
        s[2] != ':' ||
        s[3] < '0' || s[3] > '9' ||
        s[4] < '0' || s[4] > '9') {
        return false;
    }

    uint8_t h = (uint8_t)((s[0] - '0') * 10 + (s[1] - '0'));
    uint8_t m = (uint8_t)((s[3] - '0') * 10 + (s[4] - '0'));
    if (h >= 24U || m >= 60U) {
        return false;
    }

    *hour = h;
    *minute = m;
    return true;
}

static bool parse_hhmmss(const char *s,
                         uint8_t *hour,
                         uint8_t *minute,
                         uint8_t *second)
{
    if (s[0] < '0' || s[0] > '9' ||
        s[1] < '0' || s[1] > '9' ||
        s[2] != ':' ||
        s[3] < '0' || s[3] > '9' ||
        s[4] < '0' || s[4] > '9' ||
        s[5] != ':' ||
        s[6] < '0' || s[6] > '9' ||
        s[7] < '0' || s[7] > '9') {
        return false;
    }

    uint8_t h = (uint8_t)((s[0] - '0') * 10 + (s[1] - '0'));
    uint8_t m = (uint8_t)((s[3] - '0') * 10 + (s[4] - '0'));
    uint8_t sec = (uint8_t)((s[6] - '0') * 10 + (s[7] - '0'));
    if (h >= 24U || m >= 60U || sec >= 60U) {
        return false;
    }

    *hour = h;
    *minute = m;
    *second = sec;
    return true;
}

static bool handle_sched_command(const char *payload)
{
    if (strcmp(payload, "NONE") == 0) {
        AppState_SetSchedules(NULL, 0U);
        return true;
    }

    DoseSchedule_t parsed[APP_MAX_SCHEDULES];
    uint8_t count = 0U;
    const char *cursor = payload;

    while (*cursor != '\0') {
        if (count >= APP_MAX_SCHEDULES) {
            return false;
        }

        uint8_t hour = 0U;
        uint8_t minute = 0U;
        if (!parse_hhmm(cursor, &hour, &minute)) {
            return false;
        }

        parsed[count++] = (DoseSchedule_t){
            .hour = hour,
            .minute = minute,
            .enabled = true
        };

        cursor += 5;
        if (*cursor == ',') {
            cursor++;
            if (*cursor == '\0') {
                return false;
            }
        } else if (*cursor != '\0') {
            return false;
        }
    }

    if (count == 0U) {
        return false;
    }

    AppState_SetSchedules(parsed, count);
    return true;
}

bool AppProtocol_ProcessLine(const char *line,
                             StationInputs_t *inputs,
                             bool *sync_requested)
{
    if (sync_requested != NULL) {
        *sync_requested = false;
    }
    if (line == NULL) {
        return false;
    }

    if (strcmp(line, "SYNC") == 0) {
        if (sync_requested != NULL) {
            *sync_requested = true;
        }
        return true;
    }

    if (strcmp(line, "FILL|1") == 0) {
        AppState_SetWaterFilling(true);
        return true;
    }

    if (strcmp(line, "FILL|0") == 0) {
        AppState_SetWaterFilling(false);
        return true;
    }

    if (strncmp(line, "TIME|", 5) == 0) {
        uint8_t hour = 0U;
        uint8_t minute = 0U;
        uint8_t second = 0U;
        size_t line_length = strlen(line);
        bool valid_time = false;
        if (line_length == 10U) {
            valid_time = parse_hhmm(line + 5, &hour, &minute);
        } else if (line_length == 13U) {
            valid_time = parse_hhmmss(line + 5, &hour, &minute, &second);
        }
        if (!valid_time) {
            return false;
        }
        if (inputs != NULL) {
            inputs->hour = hour;
            inputs->minute = minute;
            inputs->second = second;
        }
        return true;
    }

    if (strncmp(line, "SCHED|", 6) == 0) {
        return handle_sched_command(line + 6);
    }

    return false;
}

int AppProtocol_FormatState(char *buf, size_t size, StationState_t state)
{
    if (buf == NULL || size == 0U) {
        return -1;
    }
    return snprintf(buf, size, "STATE|%s", AppState_GetStateString(state));
}

int AppProtocol_FormatWater(char *buf, size_t size, bool water_ok)
{
    if (buf == NULL || size == 0U) {
        return -1;
    }
    return snprintf(buf, size, "WATER|%u", water_ok ? 1U : 0U);
}

int AppProtocol_FormatFill(char *buf, size_t size, bool filling)
{
    if (buf == NULL || size == 0U) {
        return -1;
    }
    return snprintf(buf, size, "FILL|%u", filling ? 1U : 0U);
}

int AppProtocol_FormatDose(char *buf, size_t size, const DoseEvent_t *event)
{
    if (buf == NULL || size == 0U || event == NULL) {
        return -1;
    }
    return snprintf(buf, size, "DOSE|%s|%02u:%02u",
                    event->taken_on_time ? "TAKEN_ON_TIME" : "MISSED",
                    (unsigned int)event->scheduled_hour,
                    (unsigned int)event->scheduled_minute);
}
