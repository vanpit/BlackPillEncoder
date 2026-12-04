#include "hid_protocol.h"
#include "config_storage.h"
#include "profile_manager.h"
#include <stddef.h>
#include <string.h>

#define COMMAND_QUEUE_SIZE 8U
#define RESPONSE_QUEUE_SIZE 12U
#define EVENT_QUEUE_SIZE 12U

static volatile uint8_t command_head;
static volatile uint8_t command_tail;
static uint8_t command_queue[COMMAND_QUEUE_SIZE][HID_REPORT_BYTES];
static uint8_t command_lengths[COMMAND_QUEUE_SIZE];
static volatile bool command_overflow_pending;
static volatile uint8_t command_overflow_command;
static volatile uint16_t command_overflow_request_id;
static uint8_t response_head;
static uint8_t response_tail;
static HidReport response_queue[RESPONSE_QUEUE_SIZE];
static uint8_t event_head;
static uint8_t event_tail;
static HidReport event_queue[EVENT_QUEUE_SIZE];
static DeviceConfig runtime_config;
static uint8_t runtime_profile;
static uint8_t runtime_button;
static int64_t runtime_position;
static uint32_t runtime_dropped;
static uint16_t event_sequence;

static uint16_t read_u16(const uint8_t *bytes)
{
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8);
}

static uint8_t crc8(const uint8_t *data, uint32_t length)
{
    uint8_t crc = 0U;
    for (uint32_t i = 0U; i < length; ++i) {
        crc ^= data[i];
        for (uint32_t bit = 0U; bit < 8U; ++bit) {
            crc = (crc & 0x80U) != 0U ? (uint8_t)((crc << 1) ^ 0x07U) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

static bool push_response(const HidReport *report)
{
    const uint8_t next = (uint8_t)((response_head + 1U) % RESPONSE_QUEUE_SIZE);
    if (next == response_tail) {
        return false;
    }
    response_queue[response_head] = *report;
    response_head = next;
    return true;
}

static void make_response(uint8_t command, uint8_t status, uint16_t request_id,
                          const uint8_t *payload, uint8_t payload_length)
{
    HidReport response = {{0}};
    if (payload_length > HID_MAX_RESPONSE_PAYLOAD) {
        status = HID_STATUS_BAD_LENGTH;
        payload = NULL;
        payload_length = 0U;
    }
    response.bytes[0] = HID_REPORT_RESPONSE;
    response.bytes[1] = (uint8_t)CONFIG_PROTOCOL_VERSION;
    response.bytes[2] = 0U;
    response.bytes[3] = command;
    response.bytes[4] = status;
    response.bytes[5] = (uint8_t)request_id;
    response.bytes[6] = (uint8_t)(request_id >> 8);
    response.bytes[7] = payload_length;
    if (payload != NULL && payload_length != 0U) {
        memcpy(&response.bytes[8], payload, payload_length);
    }
    response.bytes[63] = crc8(&response.bytes[1], 62U);
    (void)push_response(&response);
}

static void respond_to_overflow(void)
{
    const uint8_t command = command_overflow_command;
    const uint16_t request_id = command_overflow_request_id;
    command_overflow_pending = false;
    make_response(command, HID_STATUS_BUSY, request_id, NULL, 0U);
}

static void encode_config(uint8_t payload[16])
{
    payload[0] = (uint8_t)CONFIG_PROTOCOL_VERSION;
    payload[1] = 0U;
    payload[2] = (uint8_t)ENCODER_NATIVE_RESOLUTION;
    payload[3] = (uint8_t)(ENCODER_NATIVE_RESOLUTION >> 8);
    payload[4] = (uint8_t)runtime_config.resolution_divider;
    payload[5] = (uint8_t)(runtime_config.resolution_divider >> 8);
    payload[6] = (uint8_t)runtime_config.media_resolution_divider;
    payload[7] = (uint8_t)(runtime_config.media_resolution_divider >> 8);
    payload[8] = runtime_config.invert_direction ? 1U : 0U;
    payload[9] = (uint8_t)runtime_config.report_interval_ms;
    payload[10] = (uint8_t)(runtime_config.report_interval_ms >> 8);
    payload[11] = runtime_config.acceleration_enabled ? 1U : 0U;
    payload[12] = runtime_config.acceleration_factor;
    payload[13] = runtime_config.media_acceleration_enabled ? 1U : 0U;
    payload[14] = runtime_config.media_acceleration_factor;
    payload[15] = runtime_profile;
}

static bool decode_config(const uint8_t *payload, uint8_t length,
                          DeviceConfig *config, uint8_t *profile)
{
    if (length != 12U) {
        return false;
    }
    config->resolution_divider = read_u16(payload);
    config->media_resolution_divider = read_u16(&payload[2]);
    if (payload[4] > 1U || payload[7] > 1U || payload[9] > 1U || payload[11] > 1U) {
        return false;
    }
    config->invert_direction = payload[4] != 0U;
    config->report_interval_ms = read_u16(&payload[5]);
    config->acceleration_enabled = payload[7] != 0U;
    config->acceleration_factor = payload[8];
    config->media_acceleration_enabled = payload[9] != 0U;
    config->media_acceleration_factor = payload[10];
    *profile = payload[11];
    return Config_IsValid(config) && *profile <= PROFILE_MEDIA;
}

void HidProtocol_Init(void)
{
    command_head = command_tail = 0U;
    command_overflow_pending = false;
    response_head = response_tail = 0U;
    event_head = event_tail = 0U;
    event_sequence = 0U;
    Config_SetDefaults(&runtime_config);
    (void)ConfigStorage_Load(&runtime_config);
    runtime_profile = PROFILE_CUSTOM;
    runtime_button = 0U;
    runtime_position = 0;
    runtime_dropped = 0U;
}

bool HidProtocol_QueueCommand(const uint8_t report[HID_REPORT_BYTES], uint8_t actual_length)
{
    if (actual_length > HID_REPORT_BYTES) {
        return false;
    }
    const uint8_t next = (uint8_t)((command_head + 1U) % COMMAND_QUEUE_SIZE);
    if (next == command_tail) {
        command_overflow_command = actual_length > 3U ? report[3] : 0U;
        command_overflow_request_id = actual_length > 5U ? read_u16(&report[4]) : 0U;
        command_overflow_pending = true;
        return false;
    }
    memcpy(command_queue[command_head], report, HID_REPORT_BYTES);
    command_lengths[command_head] = actual_length;
    command_head = next;
    return true;
}

bool HidProtocol_PopResponse(HidReport *report)
{
    if (response_tail == response_head) {
        return false;
    }
    *report = response_queue[response_tail];
    response_tail = (uint8_t)((response_tail + 1U) % RESPONSE_QUEUE_SIZE);
    return true;
}

bool HidProtocol_PopEvent(HidReport *report)
{
    if (event_tail == event_head) {
        return false;
    }
    *report = event_queue[event_tail];
    event_tail = (uint8_t)((event_tail + 1U) % EVENT_QUEUE_SIZE);
    return true;
}

bool HidProtocol_QueueEncoderEvent(const EncoderEvent *event)
{
    const uint8_t next = (uint8_t)((event_head + 1U) % EVENT_QUEUE_SIZE);
    if (next == event_tail) {
        ++runtime_dropped;
        return false;
    }
    HidReport report = {{0}};
    report.bytes[0] = HID_REPORT_EVENT;
    report.bytes[1] = (uint8_t)event->sequence;
    report.bytes[2] = (uint8_t)(event->sequence >> 8);
    const uint32_t raw = (uint32_t)event->raw_delta;
    const uint32_t scaled = (uint32_t)event->scaled_delta;
    const uint64_t position = (uint64_t)event->position;
    for (uint8_t i = 0U; i < 4U; ++i) {
        report.bytes[3U + i] = (uint8_t)(raw >> (8U * i));
        report.bytes[7U + i] = (uint8_t)(scaled >> (8U * i));
    }
    for (uint8_t i = 0U; i < 8U; ++i) {
        report.bytes[11U + i] = (uint8_t)(position >> (8U * i));
    }
    report.bytes[19] = (uint8_t)event->rotation_speed_rpm;
    report.bytes[20] = (uint8_t)(event->rotation_speed_rpm >> 8);
    report.bytes[21] = event->button_state;
    report.bytes[22] = event->active_profile;
    event_queue[event_head] = report;
    event_head = next;
    return true;
}

void HidProtocol_QueueProfileChange(uint8_t active_profile, uint8_t button_state)
{
    const uint8_t payload[2] = {active_profile, button_state};
    make_response(0x80U, HID_STATUS_OK, 0U, payload, sizeof(payload));
}

void HidProtocol_ClearMotionEvents(void)
{
    event_tail = event_head;
}

bool HidProtocol_GetConfig(DeviceConfig *config)
{
    if (config == NULL) {
        return false;
    }
    *config = runtime_config;
    return true;
}

void HidProtocol_SetRuntimeState(const DeviceConfig *config, uint8_t active_profile,
                                 uint8_t button_state, int64_t position,
                                 uint32_t dropped_events)
{
    runtime_config = *config;
    runtime_profile = active_profile;
    runtime_button = button_state;
    runtime_position = position;
    runtime_dropped = dropped_events;
}

uint8_t HidProtocol_ProcessOne(void)
{
    if (command_tail == command_head) {
        if (command_overflow_pending) {
            respond_to_overflow();
            return 1U;
        }
        return 0U;
    }
    uint8_t report[HID_REPORT_BYTES];
    const uint8_t actual_length = command_lengths[command_tail];
    memcpy(report, command_queue[command_tail], sizeof(report));
    command_tail = (uint8_t)((command_tail + 1U) % COMMAND_QUEUE_SIZE);

    uint8_t status = HID_STATUS_OK;
    uint8_t command = actual_length > 3U ? report[3] : 0U;
    const uint16_t request_id = actual_length > 5U ? read_u16(&report[4]) : 0U;
    const uint8_t length = report[6];
    uint8_t response_payload[HID_MAX_PAYLOAD] = {0};
    uint8_t response_length = 0U;

    if (actual_length != HID_REPORT_BYTES) {
        status = HID_STATUS_BAD_LENGTH;
    } else if (report[0] != HID_REPORT_COMMAND ||
               crc8(&report[1], 62U) != report[63]) {
        status = HID_STATUS_BAD_REPORT;
    } else if (read_u16(&report[1]) != CONFIG_PROTOCOL_VERSION) {
        status = HID_STATUS_BAD_VERSION;
    } else if (length > HID_MAX_PAYLOAD || (uint16_t)length + 7U > 63U) {
        status = HID_STATUS_BAD_LENGTH;
    } else {
        switch ((HidCommand)command) {
        case CMD_GET_DEVICE_INFO: {
            if (length != 0U) { status = HID_STATUS_BAD_LENGTH; break; }
            response_payload[0] = 1U;
            response_payload[1] = 0U;
            response_payload[2] = (uint8_t)ENCODER_NATIVE_RESOLUTION;
            response_payload[3] = (uint8_t)(ENCODER_NATIVE_RESOLUTION >> 8);
            response_payload[4] = 0U;
            response_payload[5] = 2U;
            const volatile uint8_t *uid = (const volatile uint8_t *)0x1FFF7A10UL;
            for (uint8_t i = 0U; i < 12U; ++i) {
                response_payload[6U + i] = uid[i];
            }
            response_length = 18U;
            break;
        }
        case CMD_GET_CONFIG:
            if (length != 0U) { status = HID_STATUS_BAD_LENGTH; break; }
            encode_config(response_payload);
            response_length = 16U;
            break;
        case CMD_SET_CONFIG: {
            DeviceConfig next_config = runtime_config;
            uint8_t next_profile = runtime_profile;
            if (!decode_config(&report[7], length, &next_config, &next_profile)) {
                status = HID_STATUS_BAD_VALUE;
                break;
            }
            runtime_config = next_config;
            (void)ProfileManager_Set(next_profile);
            break;
        }
        case CMD_SAVE_CONFIG:
            if (length != 0U) { status = HID_STATUS_BAD_LENGTH; break; }
            if (!ConfigStorage_Save(&runtime_config)) { status = HID_STATUS_STORAGE_ERROR; }
            break;
        case CMD_RESET_CONFIG:
            if (length != 0U) { status = HID_STATUS_BAD_LENGTH; break; }
            Config_SetDefaults(&runtime_config);
            (void)ProfileManager_Set(PROFILE_CUSTOM);
            break;
        case CMD_GET_STATUS:
            if (length != 0U) { status = HID_STATUS_BAD_LENGTH; break; }
            response_payload[0] = runtime_profile;
            response_payload[1] = runtime_button;
            for (uint8_t i = 0U; i < 8U; ++i) {
                response_payload[2U + i] = (uint8_t)((uint64_t)runtime_position >> (8U * i));
            }
            for (uint8_t i = 0U; i < 4U; ++i) {
                response_payload[10U + i] = (uint8_t)(runtime_dropped >> (8U * i));
            }
            response_length = 14U;
            break;
        case CMD_GET_ACTIVE_PROFILE:
            if (length != 0U) { status = HID_STATUS_BAD_LENGTH; break; }
            response_payload[0] = runtime_profile;
            response_length = 1U;
            break;
        case CMD_SET_ACTIVE_PROFILE:
            if (length != 1U) { status = HID_STATUS_BAD_LENGTH; break; }
            if (!ProfileManager_Set(report[7])) { status = HID_STATUS_BAD_VALUE; }
            break;
        case CMD_GET_POSITION:
            if (length != 0U) { status = HID_STATUS_BAD_LENGTH; break; }
            for (uint8_t i = 0U; i < 8U; ++i) {
                response_payload[i] = (uint8_t)((uint64_t)runtime_position >> (8U * i));
            }
            response_length = 8U;
            break;
        case CMD_RESET_POSITION:
            if (length != 0U) { status = HID_STATUS_BAD_LENGTH; break; }
            Runtime_ResetPosition();
            break;
        case CMD_PING:
            if (length > HID_MAX_RESPONSE_PAYLOAD) { status = HID_STATUS_BAD_LENGTH; break; }
            memcpy(response_payload, &report[7], length);
            response_length = length;
            break;
        default:
            status = HID_STATUS_UNKNOWN_COMMAND;
            break;
        }
    }

    HidProtocol_SetRuntimeState(&runtime_config, ProfileManager_Get(), runtime_button,
                                runtime_position, runtime_dropped);
    make_response(command, status, request_id, response_payload, response_length);
    if (command_overflow_pending) {
        respond_to_overflow();
    }
    return 1U;
}
