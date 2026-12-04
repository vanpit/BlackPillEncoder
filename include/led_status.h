#ifndef LED_STATUS_H
#define LED_STATUS_H

#include <stdint.h>

void LedStatus_Init(void);
void LedStatus_Update(uint32_t now_ms, uint8_t active_profile);

#endif
