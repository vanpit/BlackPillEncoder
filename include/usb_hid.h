#ifndef USB_HID_H
#define USB_HID_H

#include <stdbool.h>
#include <stdint.h>

void UsbHid_Init(void);
void UsbHid_Poll(void);
void UsbHid_ClearPendingMotion(void);
bool UsbHid_SendMediaUsage(uint8_t usage);
void UsbHid_SendMediaRelease(void);
bool UsbHid_SendReport(const uint8_t *report, uint16_t length);

#endif
