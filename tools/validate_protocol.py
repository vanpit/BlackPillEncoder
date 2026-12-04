import re
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
USB_SOURCE = ROOT / "src" / "usb_hid.c"
USB_CONFIG = ROOT / "include" / "usbd_conf.h"
SPEC = ROOT / "docs" / "customhid_porotocol.md"


def fail(message):
    raise SystemExit(message)


def parse_descriptor():
    source = USB_SOURCE.read_text(encoding="utf-8")
    block = source.split("static uint8_t report_descriptor[] = {", 1)[1].split("};", 1)[0]
    data = [int(value, 16) for value in re.findall(r"0x[0-9A-Fa-f]+", block)]
    expected_size = int(re.search(
        r"#define USBD_CUSTOM_HID_REPORT_DESC_SIZE\s+(\d+)",
        USB_CONFIG.read_text(encoding="utf-8"),
    ).group(1))
    if len(data) != expected_size:
        fail(f"Report descriptor is {len(data)} bytes; configured size is {expected_size}.")

    report_size = 0
    report_count = 0
    report_id = 0
    usage_page = 0
    local_usages = []
    collections = []
    report_bits = {}
    offset = 0
    while offset < len(data):
        prefix = data[offset]
        offset += 1
        if prefix == 0xFE:
            fail("Long HID items are not expected in this descriptor.")
        size = (0, 1, 2, 4)[prefix & 0x03]
        item_type = (prefix >> 2) & 0x03
        tag = (prefix >> 4) & 0x0F
        value = int.from_bytes(data[offset:offset + size], "little")
        offset += size

        if item_type == 1:
            if tag == 0:
                usage_page = value
            elif tag == 7:
                report_size = value
            elif tag == 8:
                report_id = value
            elif tag == 9:
                report_count = value
        elif item_type == 2 and tag == 0:
            local_usages.append(value)
        elif item_type == 0:
            if tag == 10:
                if value == 1:
                    collections.append((usage_page, local_usages[0] if local_usages else None))
                local_usages = []
            elif tag == 12:
                local_usages = []
            elif tag in (8, 9, 11):
                direction = {8: "input", 9: "output", 11: "feature"}[tag]
                key = (direction, report_id)
                report_bits[key] = report_bits.get(key, 0) + report_size * report_count
                local_usages = []

    if collections != [(0xFF00, 0x01), (0x000C, 0x01)]:
        fail(f"Unexpected top-level HID collections: {collections!r}")
    expected_bits = {
        ("input", 1): 22 * 8,
        ("input", 2): 8,
        ("input", 3): 63 * 8,
        ("output", 4): 63 * 8,
    }
    if report_bits != expected_bits:
        fail(f"Unexpected report sizes: {report_bits!r}")


def crc8(data):
    crc = 0
    for value in data:
        crc ^= value
        for _ in range(8):
            crc = ((crc << 1) ^ 0x07) & 0xFF if crc & 0x80 else (crc << 1) & 0xFF
    return crc


def parse_hex_block(text, heading):
    section = text.split(heading, 1)[1]
    block = section.split("```text", 1)[1].split("```", 1)[0]
    return bytes.fromhex(block)


def validate_examples():
    text = SPEC.read_text(encoding="utf-8")
    request = parse_hex_block(text, "`GET_CONFIG`, request ID")
    response = parse_hex_block(text, "Successful default configuration response")
    event = parse_hex_block(text, "Encoder event example")
    if len(request) != 64 or request[0] != 4 or crc8(request[1:63]) != request[63]:
        fail("GET_CONFIG request example is malformed or has an invalid CRC.")
    if len(response) != 64 or response[0] != 3 or crc8(response[1:63]) != response[63]:
        fail("GET_CONFIG response example is malformed or has an invalid CRC.")
    if len(event) != 23 or event[0] != 1:
        fail("Encoder event example does not match the specified 23-byte report.")


if __name__ == "__main__":
    parse_descriptor()
    validate_examples()
    print("HID descriptor and protocol examples are consistent.")
