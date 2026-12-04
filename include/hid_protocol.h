#ifndef HID_PROTOCOL_H
#define HID_PROTOCOL_H

#include "config.h"
#include <stdbool.h>
#include <stdint.h>

enum {
    HID_REPORT_EVENT = 1,
    HID_REPORT_MEDIA = 2,
    HID_REPORT_RESPONSE = 3,
    HID_REPORT_COMMAND = 4,
    HID_REPORT_BYTES = 64,
    HID_MAX_PAYLOAD = 56,
    HID_MAX_RESPONSE_PAYLOAD = 55
};

typedef enum {
    CMD_GET_DEVICE_INFO = 0x01,
    CMD_GET_CONFIG = 0x02,
    CMD_SET_CONFIG = 0x03,
    CMD_SAVE_CONFIG = 0x04,
    CMD_RESET_CONFIG = 0x05,
    CMD_GET_STATUS = 0x06,
    CMD_GET_ACTIVE_PROFILE = 0x07,
    CMD_SET_ACTIVE_PROFILE = 0x08,
    CMD_GET_POSITION = 0x09,
    CMD_RESET_POSITION = 0x0A,
    CMD_PING = 0x0B
} HidCommand;

typedef enum {
    HID_STATUS_OK = 0,
    HID_STATUS_BAD_REPORT = 1,
    HID_STATUS_BAD_VERSION = 2,
    HID_STATUS_BAD_LENGTH = 3,
    HID_STATUS_UNKNOWN_COMMAND = 4,
    HID_STATUS_BAD_VALUE = 5,
    HID_STATUS_STORAGE_ERROR = 6,
    HID_STATUS_BUSY = 7
} HidStatus;

typedef struct {
    uint8_t bytes[HID_REPORT_BYTES];
} HidReport;

typedef struct {
    uint16_t sequence;
    int32_t raw_delta;
    int32_t scaled_delta;
    int64_t position;
    uint16_t rotation_speed_rpm;
    uint8_t button_state;
    uint8_t active_profile;
} EncoderEvent;

void HidProtocol_Init(void);
bool HidProtocol_QueueCommand(const uint8_t report[HID_REPORT_BYTES], uint8_t actual_length);
bool HidProtocol_PopResponse(HidReport *report);
bool HidProtocol_PopEvent(HidReport *report);
bool HidProtocol_QueueEncoderEvent(const EncoderEvent *event);
void HidProtocol_QueueProfileChange(uint8_t active_profile, uint8_t button_state);
void HidProtocol_ClearMotionEvents(void);
bool HidProtocol_GetConfig(DeviceConfig *config);
uint8_t HidProtocol_ProcessOne(void);
void HidProtocol_SetRuntimeState(const DeviceConfig *config, uint8_t active_profile,
                                 uint8_t button_state, int64_t position,
                                 uint32_t dropped_events);

#endif
