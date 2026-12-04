#ifndef ENCODER_SCALING_H
#define ENCODER_SCALING_H

#include "config.h"
#include <stdint.h>

typedef struct {
    int64_t remainder;
} EncoderScaler;

void EncoderScaler_Reset(EncoderScaler *scaler);
int32_t EncoderScaler_Apply(EncoderScaler *scaler, int32_t raw_delta,
                            uint16_t divider, bool acceleration_enabled,
                            uint8_t acceleration_factor, uint32_t speed_rpm);

#endif
