#include "button.h"
#include "config.h"
#include "encoder.h"
#include "hid_protocol.h"
#include "led_status.h"
#include "profile_manager.h"
#include "stm32f4xx_hal.h"
#include "usb_hid.h"
#include <limits.h>
#include <string.h>

#define MEDIA_QUEUE_SIZE 32U

static DeviceConfig device_config;
static int64_t encoder_position;
static uint32_t dropped_media_steps;
static uint32_t dropped_custom_reports;
static uint16_t event_sequence;
static int32_t custom_raw_accumulator;
static int32_t custom_scaled_accumulator;
static uint32_t last_report_ms;
static uint32_t last_sample_ms;
static uint32_t last_motion_ms;
static uint32_t current_speed_rpm;
static int8_t media_queue[MEDIA_QUEUE_SIZE];
static uint8_t media_head;
static uint8_t media_tail;
static bool media_press_active;
static uint32_t media_press_started;

static void SystemClock_Config(void);
static bool configs_equal(const DeviceConfig *left, const DeviceConfig *right);
void Error_Handler(void);

void Runtime_ClearMotionQueues(void)
{
    media_head = media_tail = 0U;
    custom_raw_accumulator = 0;
    custom_scaled_accumulator = 0;
    media_press_active = false;
}

uint8_t Runtime_GetButtonState(void)
{
    return Button_IsPressed() ? 1U : 0U;
}

void Runtime_ResetPosition(void)
{
    encoder_position = 0;
}

static void queue_media_steps(int32_t steps)
{
    if (steps == 0) {
        return;
    }
    const int8_t direction = steps > 0 ? 1 : -1;
    const uint32_t count = steps > 0 ? (uint32_t)steps : (uint32_t)(-(int64_t)steps);
    const uint8_t available =
        (uint8_t)((media_tail + MEDIA_QUEUE_SIZE - media_head - 1U) % MEDIA_QUEUE_SIZE);
    const uint32_t accepted = count < available ? count : available;
    for (uint32_t i = 0U; i < accepted; ++i) {
        media_queue[media_head] = direction;
        media_head = (uint8_t)((media_head + 1U) % MEDIA_QUEUE_SIZE);
    }
    if (count > accepted) {
        const uint32_t dropped = count - accepted;
        dropped_media_steps = UINT32_MAX - dropped_media_steps < dropped ?
                              UINT32_MAX : dropped_media_steps + dropped;
    }
}

static void update_speed(uint32_t now_ms, int32_t delta)
{
    if (delta != 0) {
        uint32_t elapsed = now_ms - last_motion_ms;
        if (elapsed == 0U) {
            elapsed = 1U;
        }
        const uint64_t magnitude = delta < 0 ? (uint64_t)(-(int64_t)delta) : (uint64_t)delta;
        const uint64_t rpm = magnitude * 60000ULL /
                             ((uint64_t)ENCODER_NATIVE_RESOLUTION * elapsed);
        current_speed_rpm = rpm > UINT16_MAX ? UINT16_MAX : (uint32_t)rpm;
        last_motion_ms = now_ms;
    } else if ((uint32_t)(now_ms - last_motion_ms) > 500U) {
        current_speed_rpm = 0U;
    }
}

static bool configs_equal(const DeviceConfig *left, const DeviceConfig *right)
{
    return left->resolution_divider == right->resolution_divider &&
           left->media_resolution_divider == right->media_resolution_divider &&
           left->invert_direction == right->invert_direction &&
           left->report_interval_ms == right->report_interval_ms &&
           left->acceleration_enabled == right->acceleration_enabled &&
           left->acceleration_factor == right->acceleration_factor &&
           left->media_acceleration_enabled == right->media_acceleration_enabled &&
           left->media_acceleration_factor == right->media_acceleration_factor;
}

static void sample_encoder(uint32_t now_ms)
{
    int32_t delta = Encoder_ReadDelta();
    if (device_config.invert_direction) {
        delta = -delta;
    }
    update_speed(now_ms, delta);
    if (delta > 0 && encoder_position > INT64_MAX - delta) {
        encoder_position = INT64_MAX;
    } else if (delta < 0 && encoder_position < INT64_MIN - delta) {
        encoder_position = INT64_MIN;
    } else {
        encoder_position += delta;
    }
    if (delta == 0) {
        return;
    }

    const ActiveProfile profile = ProfileManager_Get();
    const int32_t scaled = ProfileManager_ScaleDelta(delta, current_speed_rpm,
                                                      &device_config, profile);
    if (profile == PROFILE_MEDIA) {
        queue_media_steps(scaled);
    } else {
        custom_raw_accumulator += delta;
        custom_scaled_accumulator += scaled;
    }
}

static void send_custom_event(uint32_t now_ms)
{
    if (ProfileManager_Get() != PROFILE_CUSTOM ||
        (uint32_t)(now_ms - last_report_ms) < device_config.report_interval_ms ||
        custom_raw_accumulator == 0) {
        return;
    }

    EncoderEvent event = {0};
    event.sequence = ++event_sequence;
    event.raw_delta = custom_raw_accumulator;
    event.scaled_delta = custom_scaled_accumulator;
    event.position = encoder_position;
    event.rotation_speed_rpm = (uint16_t)current_speed_rpm;
    event.button_state = Runtime_GetButtonState();
    event.active_profile = (uint8_t)ProfileManager_Get();
    if (!HidProtocol_QueueEncoderEvent(&event)) {
        ++dropped_custom_reports;
    }
    custom_raw_accumulator = 0;
    custom_scaled_accumulator = 0;
    last_report_ms = now_ms;
}

static void service_media(uint32_t now_ms)
{
    if (media_press_active) {
        if ((uint32_t)(now_ms - media_press_started) >= 6U) {
            UsbHid_SendMediaRelease();
            media_press_active = false;
        }
        return;
    }
    if (ProfileManager_Get() != PROFILE_MEDIA || media_tail == media_head) {
        return;
    }

    const uint8_t usage = media_queue[media_tail] > 0 ? 1U : 2U;
    if (UsbHid_SendMediaUsage(usage)) {
        media_tail = (uint8_t)((media_tail + 1U) % MEDIA_QUEUE_SIZE);
        media_press_active = true;
        media_press_started = now_ms;
    }
}

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    Encoder_Init();
    Button_Init();
    LedStatus_Init();
    ProfileManager_Init();
    HidProtocol_Init();
    (void)HidProtocol_GetConfig(&device_config);
    UsbHid_Init();

    last_sample_ms = HAL_GetTick();
    last_report_ms = last_sample_ms;
    last_motion_ms = last_sample_ms;

    for (;;) {
        const uint32_t now_ms = HAL_GetTick();
        if ((uint32_t)(now_ms - last_sample_ms) >= 1U) {
            last_sample_ms = now_ms;
            sample_encoder(now_ms);
        }

        Button_Update(now_ms);
        if (Button_TakePressEvent()) {
            const uint8_t next = ProfileManager_Get() == PROFILE_CUSTOM ?
                                 PROFILE_MEDIA : PROFILE_CUSTOM;
            (void)ProfileManager_Set(next);
        }

        if (HidProtocol_ProcessOne() != 0U) {
            DeviceConfig updated;
            if (HidProtocol_GetConfig(&updated) && !configs_equal(&updated, &device_config)) {
                device_config = updated;
                ProfileManager_ResetMotion();
                HidProtocol_ClearMotionEvents();
                UsbHid_ClearPendingMotion();
                Runtime_ClearMotionQueues();
            }
        }

        send_custom_event(now_ms);
        HidProtocol_SetRuntimeState(&device_config, (uint8_t)ProfileManager_Get(),
                                    Runtime_GetButtonState(), encoder_position,
                                    dropped_media_steps + dropped_custom_reports);
        LedStatus_Update(now_ms, (uint8_t)ProfileManager_Get());
        UsbHid_Poll();
        service_media(now_ms);
        __WFI();
    }
}

void SysTick_Handler(void)
{
    HAL_IncTick();
}

static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef oscillator = {0};
    RCC_ClkInitTypeDef clocks = {0};

    oscillator.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    oscillator.HSEState = RCC_HSE_ON;
    oscillator.PLL.PLLState = RCC_PLL_ON;
    oscillator.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    oscillator.PLL.PLLM = 25U;
    oscillator.PLL.PLLN = 336U;
    oscillator.PLL.PLLP = RCC_PLLP_DIV4;
    oscillator.PLL.PLLQ = 7U;
    if (HAL_RCC_OscConfig(&oscillator) != HAL_OK) {
        Error_Handler();
    }

    clocks.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                       RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clocks.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clocks.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clocks.APB1CLKDivider = RCC_HCLK_DIV2;
    clocks.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clocks, FLASH_LATENCY_2) != HAL_OK) {
        Error_Handler();
    }
}

void Error_Handler(void)
{
    __disable_irq();
    for (;;) {
    }
}
