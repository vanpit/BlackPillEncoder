#include "config_storage.h"
#include "stm32f4xx_hal.h"
#include <string.h>

#define CONFIG_MAGIC 0x524F5443UL
#define CONFIG_COMMIT 0x54494D43UL
#define CONFIG_SCHEMA 1U
#define CONFIG_PAYLOAD_BYTES 16U
#define CONFIG_RECORD_WORDS 9U
#define CONFIG_SECTOR_A 6U
#define CONFIG_SECTOR_B 7U
#define CONFIG_ADDRESS_A 0x08040000UL
#define CONFIG_ADDRESS_B 0x08060000UL

typedef struct {
    DeviceConfig config;
    uint32_t sequence;
    uint32_t address;
    bool valid;
} StoredConfig;

static void encode_config(const DeviceConfig *config, uint8_t bytes[CONFIG_PAYLOAD_BYTES])
{
    memset(bytes, 0, CONFIG_PAYLOAD_BYTES);
    bytes[0] = (uint8_t)config->resolution_divider;
    bytes[1] = (uint8_t)(config->resolution_divider >> 8);
    bytes[2] = (uint8_t)config->media_resolution_divider;
    bytes[3] = (uint8_t)(config->media_resolution_divider >> 8);
    bytes[4] = config->invert_direction ? 1U : 0U;
    bytes[5] = (uint8_t)config->report_interval_ms;
    bytes[6] = (uint8_t)(config->report_interval_ms >> 8);
    bytes[7] = config->acceleration_enabled ? 1U : 0U;
    bytes[8] = config->acceleration_factor;
    bytes[9] = config->media_acceleration_enabled ? 1U : 0U;
    bytes[10] = config->media_acceleration_factor;
}

static void decode_config(const uint8_t bytes[CONFIG_PAYLOAD_BYTES], DeviceConfig *config)
{
    config->resolution_divider = (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8);
    config->media_resolution_divider = (uint16_t)bytes[2] | ((uint16_t)bytes[3] << 8);
    config->invert_direction = bytes[4] != 0U;
    config->report_interval_ms = (uint16_t)bytes[5] | ((uint16_t)bytes[6] << 8);
    config->acceleration_enabled = bytes[7] != 0U;
    config->acceleration_factor = bytes[8];
    config->media_acceleration_enabled = bytes[9] != 0U;
    config->media_acceleration_factor = bytes[10];
}

static uint32_t crc32(const uint8_t *data, uint32_t length)
{
    uint32_t crc = 0xFFFFFFFFUL;
    for (uint32_t i = 0U; i < length; ++i) {
        crc ^= data[i];
        for (uint32_t bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1) ^ (0xEDB88320UL & (0UL - (crc & 1UL)));
        }
    }
    return ~crc;
}

static StoredConfig read_record(uint32_t address)
{
    StoredConfig result = {0};
    const volatile uint32_t *words = (const volatile uint32_t *)address;
    if (words[0] != CONFIG_MAGIC ||
        words[2] != ((CONFIG_SCHEMA << 16) | CONFIG_PAYLOAD_BYTES) ||
        words[8] != CONFIG_COMMIT) {
        return result;
    }

    uint8_t payload[CONFIG_PAYLOAD_BYTES];
    for (uint32_t i = 0U; i < CONFIG_PAYLOAD_BYTES / 4U; ++i) {
        uint32_t word = words[3U + i];
        payload[i * 4U] = (uint8_t)word;
        payload[i * 4U + 1U] = (uint8_t)(word >> 8);
        payload[i * 4U + 2U] = (uint8_t)(word >> 16);
        payload[i * 4U + 3U] = (uint8_t)(word >> 24);
    }
    if (crc32(payload, sizeof(payload)) != words[7]) {
        return result;
    }
    if (payload[4] > 1U || payload[7] > 1U || payload[9] > 1U ||
        payload[11] != 0U || payload[12] != 0U || payload[13] != 0U ||
        payload[14] != 0U || payload[15] != 0U) {
        return result;
    }

    decode_config(payload, &result.config);
    if (!Config_IsValid(&result.config)) {
        return result;
    }
    result.sequence = words[1];
    result.address = address;
    result.valid = true;
    return result;
}

static StoredConfig newest_record(void)
{
    const StoredConfig a = read_record(CONFIG_ADDRESS_A);
    const StoredConfig b = read_record(CONFIG_ADDRESS_B);
    if (!a.valid) {
        return b;
    }
    if (!b.valid) {
        return a;
    }
    return (int32_t)(b.sequence - a.sequence) > 0 ? b : a;
}

bool ConfigStorage_Load(DeviceConfig *config)
{
    const StoredConfig stored = newest_record();
    if (!stored.valid) {
        return false;
    }
    *config = stored.config;
    return true;
}

bool ConfigStorage_Save(const DeviceConfig *config)
{
    if (!Config_IsValid(config)) {
        return false;
    }

    const StoredConfig current = newest_record();
    const uint32_t target_address =
        current.valid && current.address == CONFIG_ADDRESS_A ? CONFIG_ADDRESS_B : CONFIG_ADDRESS_A;
    const uint32_t target_sector =
        target_address == CONFIG_ADDRESS_A ? CONFIG_SECTOR_A : CONFIG_SECTOR_B;
    uint8_t payload[CONFIG_PAYLOAD_BYTES];
    encode_config(config, payload);

    FLASH_EraseInitTypeDef erase = {0};
    erase.TypeErase = FLASH_TYPEERASE_SECTORS;
    erase.Sector = target_sector;
    erase.NbSectors = 1U;
    erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;
    uint32_t sector_error = 0U;

    bool success = HAL_FLASH_Unlock() == HAL_OK;
    if (success) {
        success = HAL_FLASHEx_Erase(&erase, &sector_error) == HAL_OK;
    }
    uint32_t words[CONFIG_RECORD_WORDS] = {0};
    words[0] = CONFIG_MAGIC;
    words[1] = current.valid ? current.sequence + 1U : 1U;
    words[2] = (CONFIG_SCHEMA << 16) | CONFIG_PAYLOAD_BYTES;
    for (uint32_t i = 0U; i < CONFIG_PAYLOAD_BYTES / 4U; ++i) {
        words[3U + i] = (uint32_t)payload[i * 4U] |
                        ((uint32_t)payload[i * 4U + 1U] << 8) |
                        ((uint32_t)payload[i * 4U + 2U] << 16) |
                        ((uint32_t)payload[i * 4U + 3U] << 24);
    }
    words[7] = crc32(payload, sizeof(payload));
    words[8] = CONFIG_COMMIT;

    for (uint32_t i = 0U; success && i < CONFIG_RECORD_WORDS - 1U; ++i) {
        success = HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, target_address + i * 4U,
                                    words[i]) == HAL_OK;
    }
    if (success) {
        success = HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD,
                                    target_address + (CONFIG_RECORD_WORDS - 1U) * 4U,
                                    words[CONFIG_RECORD_WORDS - 1U]) == HAL_OK;
    }
    HAL_FLASH_Lock();
    return success && read_record(target_address).valid;
}
