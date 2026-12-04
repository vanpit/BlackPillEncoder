#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PROFILE_CUSTOM = 0,
    PROFILE_MEDIA = 1
} ActiveProfile;

typedef struct {
    uint16_t resolution_divider;
    uint16_t media_resolution_divider;
    bool invert_direction;
    uint16_t report_interval_ms;
    bool acceleration_enabled;
    uint8_t acceleration_factor;
    bool media_acceleration_enabled;
    uint8_t media_acceleration_factor;
} DeviceConfig;

enum {
    CONFIG_PROTOCOL_VERSION = 1,
    ENCODER_NATIVE_RESOLUTION = 2400
};

void Config_SetDefaults(DeviceConfig *config);
bool Config_IsValid(const DeviceConfig *config);

#endif
