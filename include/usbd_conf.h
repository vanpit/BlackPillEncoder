#ifndef USBD_CONF_H
#define USBD_CONF_H

#include "stm32f4xx.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define USBD_MAX_NUM_INTERFACES 1U
#define USBD_MAX_NUM_CONFIGURATION 1U
#define USBD_MAX_STR_DESC_SIZ 0x100U
#define USBD_SELF_POWERED 0U
#define USBD_DEBUG_LEVEL 0U
#define USBD_SUPPORT_USER_STRING_DESC 0U
#define USBD_CLASS_USER_STRING_DESC 0U
#define USBD_CLASS_BOS_ENABLED 0U

#define CUSTOM_HID_EPIN_ADDR 0x81U
#define CUSTOM_HID_EPIN_SIZE 64U
#define CUSTOM_HID_EPOUT_ADDR 0x01U
#define CUSTOM_HID_EPOUT_SIZE 64U
#define CUSTOM_HID_FS_BINTERVAL 1U
#define CUSTOM_HID_HS_BINTERVAL 1U
#define USBD_CUSTOMHID_OUTREPORT_BUF_SIZE 64U
#define USBD_CUSTOM_HID_REPORT_DESC_SIZE 68U
#define USBD_CUSTOMHID_REPORT_BUFFER_EVENT_ENABLED
#define USBD_CUSTOMHID_EP0_OUT_PREPARE_RECEIVE_DISABLED

#define USBD_malloc(size) USBD_static_malloc(size)
#define USBD_free(pointer) USBD_static_free(pointer)
#define USBD_memset memset
#define USBD_memcpy memcpy
#define USBD_Delay HAL_Delay
#define USBD_UsrLog(...)
#define USBD_ErrLog(...)
#define USBD_DbgLog(...)

void *USBD_static_malloc(uint32_t size);
void USBD_static_free(void *pointer);

#endif
