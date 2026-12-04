#ifndef PROFILE_MANAGER_H
#define PROFILE_MANAGER_H

#include "config.h"
#include <stdbool.h>
#include <stdint.h>

void ProfileManager_Init(void);
ActiveProfile ProfileManager_Get(void);
bool ProfileManager_Set(uint8_t profile);
void ProfileManager_ResetMotion(void);
int32_t ProfileManager_ScaleDelta(int32_t raw_delta, uint32_t speed_rpm,
                                  const DeviceConfig *config, ActiveProfile profile);
void Runtime_ResetPosition(void);

#endif
