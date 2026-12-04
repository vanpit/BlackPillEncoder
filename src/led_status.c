#include "led_status.h"
#include "config.h"
#include "stm32f4xx_hal.h"

static void led_set(bool on)
{
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, on ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

void LedStatus_Init(void)
{
    __HAL_RCC_GPIOC_CLK_ENABLE();
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = GPIO_PIN_13;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOC, &gpio);
    led_set(false);
}

void LedStatus_Update(uint32_t now_ms, uint8_t active_profile)
{
    const uint32_t phase = now_ms % 1000U;
    bool on;
    if (active_profile == PROFILE_MEDIA) {
        on = phase < 80U || (phase >= 200U && phase < 280U);
    } else {
        on = phase < 80U;
    }
    led_set(on);
}
