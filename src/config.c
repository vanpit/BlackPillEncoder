#include "config.h"
#include <stddef.h>

void Config_SetDefaults(DeviceConfig *config)
{
    config->resolution_divider = 1U;
    config->media_resolution_divider = 100U;
    config->invert_direction = true;
    config->report_interval_ms = 5U;
    config->acceleration_enabled = false;
    config->acceleration_factor = 2U;
    config->media_acceleration_enabled = false;
    config->media_acceleration_factor = 2U;
}

bool Config_IsValid(const DeviceConfig *config)
{
    return config != NULL &&
           config->resolution_divider >= 1U &&
           config->resolution_divider <= ENCODER_NATIVE_RESOLUTION * 10U &&
           config->media_resolution_divider >= 1U &&
           config->media_resolution_divider <= ENCODER_NATIVE_RESOLUTION * 10U &&
           config->report_interval_ms >= 1U &&
           config->report_interval_ms <= 50U &&
           config->acceleration_factor >= 1U &&
           config->acceleration_factor <= 8U &&
           config->media_acceleration_factor >= 1U &&
           config->media_acceleration_factor <= 8U;
}
