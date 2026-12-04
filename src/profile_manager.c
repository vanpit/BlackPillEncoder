#include "profile_manager.h"
#include "encoder_scaling.h"
#include "hid_protocol.h"
#include "usb_hid.h"

void Runtime_ClearMotionQueues(void);
uint8_t Runtime_GetButtonState(void);

static ActiveProfile active_profile = PROFILE_CUSTOM;
static EncoderScaler custom_scaler;
static EncoderScaler media_scaler;

void ProfileManager_Init(void)
{
    active_profile = PROFILE_CUSTOM;
    EncoderScaler_Reset(&custom_scaler);
    EncoderScaler_Reset(&media_scaler);
}

ActiveProfile ProfileManager_Get(void)
{
    return active_profile;
}

bool ProfileManager_Set(uint8_t profile)
{
    if (profile > PROFILE_MEDIA) {
        return false;
    }
    if (active_profile == (ActiveProfile)profile) {
        return true;
    }

    if (active_profile == PROFILE_MEDIA) {
        UsbHid_SendMediaRelease();
    }
    active_profile = (ActiveProfile)profile;
    ProfileManager_ResetMotion();
    HidProtocol_ClearMotionEvents();
    UsbHid_ClearPendingMotion();
    Runtime_ClearMotionQueues();
    HidProtocol_QueueProfileChange((uint8_t)active_profile, Runtime_GetButtonState());
    return true;
}

void ProfileManager_ResetMotion(void)
{
    EncoderScaler_Reset(&custom_scaler);
    EncoderScaler_Reset(&media_scaler);
}

int32_t ProfileManager_ScaleDelta(int32_t raw_delta, uint32_t speed_rpm,
                                  const DeviceConfig *config, ActiveProfile profile)
{
    if (profile == PROFILE_MEDIA) {
        return EncoderScaler_Apply(&media_scaler, raw_delta,
                                   config->media_resolution_divider,
                                   config->media_acceleration_enabled,
                                   config->media_acceleration_factor, speed_rpm);
    }
    return EncoderScaler_Apply(&custom_scaler, raw_delta, config->resolution_divider,
                               config->acceleration_enabled, config->acceleration_factor,
                               speed_rpm);
}
