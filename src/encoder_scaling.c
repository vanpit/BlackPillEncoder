#include "encoder_scaling.h"

void EncoderScaler_Reset(EncoderScaler *scaler)
{
    scaler->remainder = 0;
}

int32_t EncoderScaler_Apply(EncoderScaler *scaler, int32_t raw_delta,
                            uint16_t divider, bool acceleration_enabled,
                            uint8_t acceleration_factor, uint32_t speed_rpm)
{
    if (divider == 0U) {
        return 0;
    }

    const uint32_t multiplier =
        acceleration_enabled && speed_rpm >= 600U ? acceleration_factor : 1U;
    scaler->remainder += (int64_t)raw_delta * multiplier;
    const int64_t steps = scaler->remainder / divider;
    scaler->remainder -= steps * divider;

    if (steps > INT32_MAX) {
        return INT32_MAX;
    }
    if (steps < INT32_MIN) {
        return INT32_MIN;
    }
    return (int32_t)steps;
}
