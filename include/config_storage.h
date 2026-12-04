#ifndef CONFIG_STORAGE_H
#define CONFIG_STORAGE_H

#include "config.h"
#include <stdbool.h>

bool ConfigStorage_Load(DeviceConfig *config);
bool ConfigStorage_Save(const DeviceConfig *config);

#endif
