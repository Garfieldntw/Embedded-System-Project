#ifndef APP_PROTOCOL_H
#define APP_PROTOCOL_H

#include "app_state.h"

#include <stdbool.h>
#include <stddef.h>

bool AppProtocol_ProcessLine(const char *line,
                             StationInputs_t *inputs,
                             bool *sync_requested);

int AppProtocol_FormatState(char *buf, size_t size, StationState_t state);
int AppProtocol_FormatWater(char *buf, size_t size, bool water_ok);
int AppProtocol_FormatFill(char *buf, size_t size, bool filling);
int AppProtocol_FormatDose(char *buf, size_t size, const DoseEvent_t *event);

#endif
