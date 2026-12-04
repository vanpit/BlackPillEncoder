#ifndef BUTTON_H
#define BUTTON_H

#include <stdbool.h>
#include <stdint.h>

void Button_Init(void);
void Button_Update(uint32_t now_ms);
bool Button_IsPressed(void);
bool Button_TakePressEvent(void);

#endif
