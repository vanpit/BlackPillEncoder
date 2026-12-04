#include "button.h"
#include "stm32f4xx_hal.h"

#ifndef BUTTON_PIN
#define BUTTON_PIN GPIO_PIN_0
#endif
#ifndef BUTTON_PORT
#define BUTTON_PORT GPIOA
#endif
#ifndef BUTTON_ACTIVE_HIGH
#define BUTTON_ACTIVE_HIGH 0
#endif
#ifndef BUTTON_PULL
#define BUTTON_PULL GPIO_PULLUP
#endif
#ifndef BUTTON_GPIO_CLK_ENABLE
#define BUTTON_GPIO_CLK_ENABLE() __HAL_RCC_GPIOA_CLK_ENABLE()
#endif

static bool stable_pressed;
static bool candidate_pressed;
static bool press_event;
static uint32_t candidate_since;

static bool read_pressed(void)
{
    const GPIO_PinState state = HAL_GPIO_ReadPin(BUTTON_PORT, BUTTON_PIN);
#if BUTTON_ACTIVE_HIGH
    return state == GPIO_PIN_SET;
#else
    return state == GPIO_PIN_RESET;
#endif
}

void Button_Init(void)
{
    BUTTON_GPIO_CLK_ENABLE();
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = BUTTON_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = BUTTON_PULL;
    HAL_GPIO_Init(BUTTON_PORT, &gpio);
    stable_pressed = read_pressed();
    candidate_pressed = stable_pressed;
    press_event = false;
    candidate_since = HAL_GetTick();
}

void Button_Update(uint32_t now_ms)
{
    const bool sample = read_pressed();
    if (sample != candidate_pressed) {
        candidate_pressed = sample;
        candidate_since = now_ms;
    } else if (candidate_pressed != stable_pressed &&
               (uint32_t)(now_ms - candidate_since) >= 30U) {
        stable_pressed = candidate_pressed;
        if (stable_pressed) {
            press_event = true;
        }
    }
}

bool Button_IsPressed(void)
{
    return stable_pressed;
}

bool Button_TakePressEvent(void)
{
    const bool event = press_event;
    press_event = false;
    return event;
}
