#include "encoder.h"
#include "stm32f4xx_hal.h"

void Error_Handler(void);

static TIM_HandleTypeDef encoder_timer;
static uint16_t previous_count;

void Encoder_Init(void)
{
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_TIM4_CLK_ENABLE();

    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF2_TIM4;
    HAL_GPIO_Init(GPIOB, &gpio);

    encoder_timer.Instance = TIM4;
    encoder_timer.Init.Prescaler = 0U;
    encoder_timer.Init.CounterMode = TIM_COUNTERMODE_UP;
    encoder_timer.Init.Period = 0xFFFFU;
    encoder_timer.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    encoder_timer.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

    TIM_Encoder_InitTypeDef encoder = {0};
    encoder.EncoderMode = TIM_ENCODERMODE_TI12;
    encoder.IC1Polarity = TIM_ICPOLARITY_RISING;
    encoder.IC1Selection = TIM_ICSELECTION_DIRECTTI;
    encoder.IC1Prescaler = TIM_ICPSC_DIV1;
    encoder.IC1Filter = 8U;
    encoder.IC2Polarity = TIM_ICPOLARITY_RISING;
    encoder.IC2Selection = TIM_ICSELECTION_DIRECTTI;
    encoder.IC2Prescaler = TIM_ICPSC_DIV1;
    encoder.IC2Filter = 8U;

    if (HAL_TIM_Encoder_Init(&encoder_timer, &encoder) != HAL_OK) {
        Error_Handler();
    }
    __HAL_TIM_SET_COUNTER(&encoder_timer, 0U);
    previous_count = 0U;
    if (HAL_TIM_Encoder_Start(&encoder_timer, TIM_CHANNEL_ALL) != HAL_OK) {
        Error_Handler();
    }
}

int32_t Encoder_ReadDelta(void)
{
    const uint16_t current = (uint16_t)__HAL_TIM_GET_COUNTER(&encoder_timer);
    int32_t delta = (int32_t)current - (int32_t)previous_count;
    previous_count = current;
    if (delta > INT16_MAX) {
        delta -= 0x10000;
    } else if (delta < INT16_MIN) {
        delta += 0x10000;
    }
    return delta;
}
