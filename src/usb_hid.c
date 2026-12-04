#include "usb_hid.h"
#include "hid_protocol.h"
#include "stm32f4xx_hal.h"
#include "stm32f4xx_hal_pcd_ex.h"
#include "usbd_conf.h"
#include "usbd_core.h"
#include "usbd_customhid.h"
#include <string.h>

#define USB_FS_OUT_EP 0x01U

USBD_HandleTypeDef hUsbDeviceFS;
PCD_HandleTypeDef hpcd_USB_OTG_FS;

static uint8_t report_descriptor[] = {
    0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01,
    0x85, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08,
    0x96, 0x16, 0x00, 0x09, 0x01, 0x81, 0x02,
    0x85, 0x03, 0x96, 0x3F, 0x00, 0x09, 0x02, 0x81, 0x02,
    0x85, 0x04, 0x09, 0x03, 0x91, 0x02, 0xC0,
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x02,
    0x09, 0xE9, 0x09, 0xEA, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x02, 0x81, 0x02, 0x75, 0x06,
    0x95, 0x01, 0x81, 0x03, 0xC0
};

static uint8_t static_usb_memory[128] __attribute__((aligned(4)));
static uint8_t report_pending[HID_REPORT_BYTES];
static uint8_t media_report[2] = {HID_REPORT_MEDIA, 0U};
static uint16_t report_pending_length;
static volatile bool report_pending_valid;
static volatile bool media_release_pending;
static bool usb_ready;
static volatile bool out_endpoint_armed;

static void rearm_out_endpoint(void)
{
    if (!out_endpoint_armed && hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED &&
        USBD_CUSTOM_HID_ReceivePacket(&hUsbDeviceFS) == USBD_OK) {
        out_endpoint_armed = true;
    }
}

static uint8_t *get_device_descriptor(USBD_SpeedTypeDef speed, uint16_t *length);
static uint8_t *get_language_descriptor(USBD_SpeedTypeDef speed, uint16_t *length);
static uint8_t *get_manufacturer_descriptor(USBD_SpeedTypeDef speed, uint16_t *length);
static uint8_t *get_product_descriptor(USBD_SpeedTypeDef speed, uint16_t *length);
static uint8_t *get_serial_descriptor(USBD_SpeedTypeDef speed, uint16_t *length);
static uint8_t *get_configuration_descriptor(USBD_SpeedTypeDef speed, uint16_t *length);
static uint8_t *get_interface_descriptor(USBD_SpeedTypeDef speed, uint16_t *length);

_Static_assert(sizeof(report_descriptor) == USBD_CUSTOM_HID_REPORT_DESC_SIZE,
               "USB report descriptor length mismatch");

static USBD_DescriptorsTypeDef device_descriptors = {
    get_device_descriptor,
    get_language_descriptor,
    get_manufacturer_descriptor,
    get_product_descriptor,
    get_serial_descriptor,
    get_configuration_descriptor,
    get_interface_descriptor
};

static int8_t custom_hid_init(void)
{
    out_endpoint_armed = true;
    return (int8_t)USBD_OK;
}

static int8_t custom_hid_deinit(void)
{
    return (int8_t)USBD_OK;
}

static int8_t custom_hid_out_event(uint8_t *report)
{
    const uint32_t received = USBD_LL_GetRxDataSize(&hUsbDeviceFS, USB_FS_OUT_EP);
    out_endpoint_armed = false;
    bool queued = false;
    if (received <= HID_REPORT_BYTES) {
        queued = HidProtocol_QueueCommand(report, (uint8_t)received);
    }

    memset(report, 0, HID_REPORT_BYTES);
    if (queued || received > HID_REPORT_BYTES) {
        rearm_out_endpoint();
    }
    return (int8_t)USBD_OK;
}

static USBD_CUSTOM_HID_ItfTypeDef custom_hid_interface = {
    report_descriptor,
    custom_hid_init,
    custom_hid_deinit,
    custom_hid_out_event
};

static uint8_t *get_device_descriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    static uint8_t descriptor[] = {
        0x12, USB_DESC_TYPE_DEVICE, 0x00, 0x02,
        0x00, 0x00, 0x00, 0x40,
        0x09, 0x12, 0x02, 0x00,
        0x00, 0x01, 0x01, 0x02, 0x03, 0x01
    };
    (void)speed;
    *length = sizeof(descriptor);
    return descriptor;
}

static uint8_t *make_string_descriptor(const char *text, uint8_t *buffer, uint16_t *length)
{
    uint8_t chars = 0U;
    while (text[chars] != '\0' && chars < 62U) {
        buffer[2U + chars * 2U] = (uint8_t)text[chars];
        buffer[3U + chars * 2U] = 0U;
        ++chars;
    }
    buffer[0] = (uint8_t)(2U + chars * 2U);
    buffer[1] = USB_DESC_TYPE_STRING;
    *length = buffer[0];
    return buffer;
}

static uint8_t *get_language_descriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    static uint8_t descriptor[] = {0x04, USB_DESC_TYPE_STRING, 0x09, 0x04};
    (void)speed;
    *length = sizeof(descriptor);
    return descriptor;
}

static uint8_t *get_manufacturer_descriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    static uint8_t descriptor[16];
    (void)speed;
    return make_string_descriptor("SQ8MSX", descriptor, length);
}

static uint8_t *get_product_descriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    static uint8_t descriptor[64];
    (void)speed;
    return make_string_descriptor("Universal Rotary Controller", descriptor, length);
}

static uint8_t *get_serial_descriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    static uint8_t descriptor[50];
    static char serial[25];
    static const char digits[] = "0123456789ABCDEF";
    const volatile uint8_t *uid = (const volatile uint8_t *)0x1FFF7A10UL;
    (void)speed;
    for (uint8_t i = 0U; i < 12U; ++i) {
        serial[i * 2U] = digits[uid[i] >> 4];
        serial[i * 2U + 1U] = digits[uid[i] & 0x0FU];
    }
    serial[24] = '\0';
    return make_string_descriptor(serial, descriptor, length);
}

static uint8_t *get_configuration_descriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    static uint8_t descriptor[40];
    (void)speed;
    return make_string_descriptor("Rotary Controller", descriptor, length);
}

static uint8_t *get_interface_descriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    static uint8_t descriptor[32];
    (void)speed;
    return make_string_descriptor("Universal HID", descriptor, length);
}

static bool usb_transport_idle(void)
{
    if (!usb_ready || hUsbDeviceFS.dev_state != USBD_STATE_CONFIGURED ||
        hUsbDeviceFS.pClassDataCmsit[hUsbDeviceFS.classId] == NULL) {
        return false;
    }
    const USBD_CUSTOM_HID_HandleTypeDef *hid =
        (const USBD_CUSTOM_HID_HandleTypeDef *)hUsbDeviceFS.pClassDataCmsit[hUsbDeviceFS.classId];
    return hid->state == CUSTOM_HID_IDLE;
}

bool UsbHid_SendReport(const uint8_t *report, uint16_t length)
{
    if (!usb_transport_idle() || report == NULL || length == 0U ||
        length > HID_REPORT_BYTES) {
        return false;
    }
    if (USBD_CUSTOM_HID_SendReport(&hUsbDeviceFS, (uint8_t *)report, length) != USBD_OK) {
        return false;
    }
    return true;
}

bool UsbHid_SendMediaUsage(uint8_t usage)
{
    if (media_release_pending || usage > 2U || !usb_transport_idle()) {
        return false;
    }
    media_report[0] = HID_REPORT_MEDIA;
    media_report[1] = usage;
    return UsbHid_SendReport(media_report, sizeof(media_report));
}

void UsbHid_SendMediaRelease(void)
{
    media_release_pending = true;
}

void UsbHid_Poll(void)
{
    rearm_out_endpoint();
    if (!usb_transport_idle()) {
        return;
    }

    if (media_release_pending) {
        media_report[0] = HID_REPORT_MEDIA;
        media_report[1] = 0U;
        if (UsbHid_SendReport(media_report, sizeof(media_report))) {
            media_release_pending = false;
        }
        return;
    }

    if (!report_pending_valid) {
        HidReport next;
        if (HidProtocol_PopResponse(&next)) {
            memcpy(report_pending, next.bytes, HID_REPORT_BYTES);
            report_pending_length = HID_REPORT_BYTES;
            report_pending_valid = true;
        } else if (HidProtocol_PopEvent(&next)) {
            memcpy(report_pending, next.bytes, HID_REPORT_BYTES);
            report_pending_length = 23U;
            report_pending_valid = true;
        }
    }

    if (report_pending_valid &&
        UsbHid_SendReport(report_pending, report_pending_length)) {
        report_pending_valid = false;
    }
}

void UsbHid_ClearPendingMotion(void)
{
    if (report_pending_valid && report_pending[0] == HID_REPORT_EVENT) {
        report_pending_valid = false;
    }
}

void UsbHid_Init(void)
{
    report_pending_valid = false;
    media_release_pending = false;
    usb_ready = false;
    (void)USBD_Init(&hUsbDeviceFS, &device_descriptors, 0U);
    (void)USBD_RegisterClass(&hUsbDeviceFS, USBD_CUSTOM_HID_CLASS);
    (void)USBD_CUSTOM_HID_RegisterInterface(&hUsbDeviceFS, &custom_hid_interface);
    if (USBD_Start(&hUsbDeviceFS) == USBD_OK) {
        usb_ready = true;
    }
}

void HAL_PCD_MspInit(PCD_HandleTypeDef *pcd)
{
    if (pcd->Instance != USB_OTG_FS) {
        return;
    }
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USB_OTG_FS_CLK_ENABLE();

    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = GPIO_PIN_11 | GPIO_PIN_12;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF10_OTG_FS;
    HAL_GPIO_Init(GPIOA, &gpio);

    HAL_NVIC_SetPriority(OTG_FS_IRQn, 5U, 0U);
    HAL_NVIC_EnableIRQ(OTG_FS_IRQn);
}

void HAL_PCD_MspDeInit(PCD_HandleTypeDef *pcd)
{
    if (pcd->Instance != USB_OTG_FS) {
        return;
    }
    HAL_NVIC_DisableIRQ(OTG_FS_IRQn);
    HAL_GPIO_DeInit(GPIOA, GPIO_PIN_11 | GPIO_PIN_12);
    __HAL_RCC_USB_OTG_FS_CLK_DISABLE();
}

USBD_StatusTypeDef USBD_LL_Init(USBD_HandleTypeDef *device)
{
    hpcd_USB_OTG_FS.Instance = USB_OTG_FS;
    hpcd_USB_OTG_FS.Init.dev_endpoints = 4U;
    hpcd_USB_OTG_FS.Init.speed = PCD_SPEED_FULL;
    hpcd_USB_OTG_FS.Init.dma_enable = DISABLE;
    hpcd_USB_OTG_FS.Init.phy_itface = PCD_PHY_EMBEDDED;
    hpcd_USB_OTG_FS.Init.Sof_enable = DISABLE;
    hpcd_USB_OTG_FS.Init.low_power_enable = DISABLE;
    hpcd_USB_OTG_FS.Init.lpm_enable = DISABLE;
    hpcd_USB_OTG_FS.Init.vbus_sensing_enable = DISABLE;
    hpcd_USB_OTG_FS.Init.use_dedicated_ep1 = DISABLE;
    hpcd_USB_OTG_FS.pData = device;
    device->pData = &hpcd_USB_OTG_FS;
    if (HAL_PCD_Init(&hpcd_USB_OTG_FS) != HAL_OK ||
        HAL_PCDEx_SetRxFiFo(&hpcd_USB_OTG_FS, 128U) != HAL_OK ||
        HAL_PCDEx_SetTxFiFo(&hpcd_USB_OTG_FS, 0U, 64U) != HAL_OK ||
        HAL_PCDEx_SetTxFiFo(&hpcd_USB_OTG_FS, 1U, 128U) != HAL_OK) {
        return USBD_FAIL;
    }
    return USBD_OK;
}

USBD_StatusTypeDef USBD_LL_DeInit(USBD_HandleTypeDef *device)
{
    return HAL_PCD_DeInit((PCD_HandleTypeDef *)device->pData) == HAL_OK ? USBD_OK : USBD_FAIL;
}

USBD_StatusTypeDef USBD_LL_Start(USBD_HandleTypeDef *device)
{
    return HAL_PCD_Start((PCD_HandleTypeDef *)device->pData) == HAL_OK ? USBD_OK : USBD_FAIL;
}

USBD_StatusTypeDef USBD_LL_Stop(USBD_HandleTypeDef *device)
{
    return HAL_PCD_Stop((PCD_HandleTypeDef *)device->pData) == HAL_OK ? USBD_OK : USBD_FAIL;
}

USBD_StatusTypeDef USBD_LL_OpenEP(USBD_HandleTypeDef *device, uint8_t address,
                                  uint8_t type, uint16_t max_packet_size)
{
    return HAL_PCD_EP_Open((PCD_HandleTypeDef *)device->pData, address,
                           max_packet_size, type) == HAL_OK ? USBD_OK : USBD_FAIL;
}

USBD_StatusTypeDef USBD_LL_CloseEP(USBD_HandleTypeDef *device, uint8_t address)
{
    return HAL_PCD_EP_Close((PCD_HandleTypeDef *)device->pData, address) == HAL_OK ?
           USBD_OK : USBD_FAIL;
}

USBD_StatusTypeDef USBD_LL_FlushEP(USBD_HandleTypeDef *device, uint8_t address)
{
    return HAL_PCD_EP_Flush((PCD_HandleTypeDef *)device->pData, address) == HAL_OK ?
           USBD_OK : USBD_FAIL;
}

USBD_StatusTypeDef USBD_LL_StallEP(USBD_HandleTypeDef *device, uint8_t address)
{
    return HAL_PCD_EP_SetStall((PCD_HandleTypeDef *)device->pData, address) == HAL_OK ?
           USBD_OK : USBD_FAIL;
}

USBD_StatusTypeDef USBD_LL_ClearStallEP(USBD_HandleTypeDef *device, uint8_t address)
{
    return HAL_PCD_EP_ClrStall((PCD_HandleTypeDef *)device->pData, address) == HAL_OK ?
           USBD_OK : USBD_FAIL;
}

uint8_t USBD_LL_IsStallEP(USBD_HandleTypeDef *device, uint8_t address)
{
    const uint8_t endpoint = address & 0x7FU;
    PCD_HandleTypeDef *pcd = (PCD_HandleTypeDef *)device->pData;
    return (address & 0x80U) != 0U ? pcd->IN_ep[endpoint].is_stall :
                                     pcd->OUT_ep[endpoint].is_stall;
}

USBD_StatusTypeDef USBD_LL_SetUSBAddress(USBD_HandleTypeDef *device, uint8_t address)
{
    return HAL_PCD_SetAddress((PCD_HandleTypeDef *)device->pData, address) == HAL_OK ?
           USBD_OK : USBD_FAIL;
}

USBD_StatusTypeDef USBD_LL_Transmit(USBD_HandleTypeDef *device, uint8_t address,
                                    uint8_t *buffer, uint32_t size)
{
    return HAL_PCD_EP_Transmit((PCD_HandleTypeDef *)device->pData, address,
                               buffer, size) == HAL_OK ? USBD_OK : USBD_FAIL;
}

USBD_StatusTypeDef USBD_LL_PrepareReceive(USBD_HandleTypeDef *device, uint8_t address,
                                          uint8_t *buffer, uint32_t size)
{
    return HAL_PCD_EP_Receive((PCD_HandleTypeDef *)device->pData, address,
                              buffer, size) == HAL_OK ? USBD_OK : USBD_FAIL;
}

uint32_t USBD_LL_GetRxDataSize(USBD_HandleTypeDef *device, uint8_t address)
{
    return HAL_PCD_EP_GetRxCount((PCD_HandleTypeDef *)device->pData, address);
}

void USBD_LL_Delay(uint32_t delay)
{
    HAL_Delay(delay);
}

void HAL_PCD_SetupStageCallback(PCD_HandleTypeDef *pcd)
{
    (void)USBD_LL_SetupStage((USBD_HandleTypeDef *)pcd->pData, (uint8_t *)pcd->Setup);
}

void HAL_PCD_DataOutStageCallback(PCD_HandleTypeDef *pcd, uint8_t endpoint)
{
    (void)USBD_LL_DataOutStage((USBD_HandleTypeDef *)pcd->pData, endpoint,
                               pcd->OUT_ep[endpoint].xfer_buff);
}

void HAL_PCD_DataInStageCallback(PCD_HandleTypeDef *pcd, uint8_t endpoint)
{
    (void)USBD_LL_DataInStage((USBD_HandleTypeDef *)pcd->pData, endpoint,
                              pcd->IN_ep[endpoint].xfer_buff);
}

void HAL_PCD_SOFCallback(PCD_HandleTypeDef *pcd)
{
    (void)USBD_LL_SOF((USBD_HandleTypeDef *)pcd->pData);
}

void HAL_PCD_ResetCallback(PCD_HandleTypeDef *pcd)
{
    (void)USBD_LL_Reset((USBD_HandleTypeDef *)pcd->pData);
    (void)USBD_LL_SetSpeed((USBD_HandleTypeDef *)pcd->pData, USBD_SPEED_FULL);
}

void HAL_PCD_SuspendCallback(PCD_HandleTypeDef *pcd)
{
    (void)USBD_LL_Suspend((USBD_HandleTypeDef *)pcd->pData);
}

void HAL_PCD_ResumeCallback(PCD_HandleTypeDef *pcd)
{
    (void)USBD_LL_Resume((USBD_HandleTypeDef *)pcd->pData);
}

void HAL_PCD_ConnectCallback(PCD_HandleTypeDef *pcd)
{
    (void)USBD_LL_DevConnected((USBD_HandleTypeDef *)pcd->pData);
}

void HAL_PCD_DisconnectCallback(PCD_HandleTypeDef *pcd)
{
    report_pending_valid = false;
    media_release_pending = false;
    out_endpoint_armed = false;
    (void)USBD_LL_DevDisconnected((USBD_HandleTypeDef *)pcd->pData);
}

void OTG_FS_IRQHandler(void)
{
    HAL_PCD_IRQHandler(&hpcd_USB_OTG_FS);
}

void *USBD_static_malloc(uint32_t size)
{
    if (size > sizeof(static_usb_memory)) {
        return NULL;
    }
    memset(static_usb_memory, 0, sizeof(static_usb_memory));
    return static_usb_memory;
}

void USBD_static_free(void *pointer)
{
    (void)pointer;
}
