# Universal Rotary Controller Custom HID Protocol

Protocol version 1. This document defines the host/device wire format; all
multi-byte integers are little-endian. HID report IDs are the first bytes of
the corresponding HID report buffers used by HidSharp on Windows.

## USB identity and collections

| Property | Value |
|---|---|
| VID / PID | `0x1209` / `0x0002` |
| Manufacturer / product | `SQ8MSX` / `Universal Rotary Controller` |
| Serial | 24 uppercase hexadecimal characters derived from the MCU's 96-bit UID |
| USB speed | Full Speed; native STM32F411 USB FS |
| HID interfaces | One HID interface, one shared interrupt IN endpoint and one interrupt OUT endpoint |

One HID report descriptor contains two top-level Application collections:

1. Vendor-defined Custom HID: Usage Page `0xFF00`, Usage `0x01`.
2. Consumer Control: Usage Page `0x000C`, Usage `0x01`.

The collections share the interface and endpoint pair. Report IDs are unique
across both collections. Windows can expose separate HID collection paths for
the two top-level collections. For configuration, select the device with the
matching VID/PID and vendor Usage Page `0xFF00` / Usage `0x01`; do not open the
Consumer Control collection as a configuration channel.

## Report IDs

Report lengths below include the one-byte Report ID.

| ID | Direction | Length | Collection | Purpose |
|---:|---|---:|---|---|
| `0x01` | Device to host | 23 bytes | Custom | Encoder motion event |
| `0x02` | Device to host | 2 bytes | Consumer Control | Volume press/release |
| `0x03` | Device to host | 64 bytes | Custom | Command response or unsolicited notification |
| `0x04` | Host to device | 64 bytes | Custom | Command request over interrupt OUT |

Custom reports are byte arrays in the HID descriptor. Their inner fields are
encoded explicitly by firmware; C structure layout and compiler padding are
not part of the protocol. Output commands must be exactly 64 bytes. Short or
long output packets are ignored; a host should send the complete report.

### Encoder event (`0x01`)

| Offset | Size | Type | Field |
|---:|---:|---|---|
| 0 | 1 | uint8 | Report ID = `0x01` |
| 1 | 2 | uint16 | Sequence number, wraps modulo 65536 |
| 3 | 4 | int32 | `RawDelta`, native counts accumulated since last event |
| 7 | 4 | int32 | `ScaledDelta`, effective steps accumulated since last event |
| 11 | 8 | int64 | `Position`, signed running native count |
| 19 | 2 | uint16 | `RotationSpeed`, absolute RPM, saturated at 65535 |
| 21 | 1 | uint8 | Button state: 0 released, 1 pressed |
| 22 | 1 | uint8 | Active profile: 0 CUSTOM, 1 MEDIA |

`RawDelta` and `Position` are signed after applying `InvertDirection`; positive
values mean clockwise rotation when the encoder phases are wired as assumed.
Both are independent of resolution dividers and acceleration. `Position`
continues across the TIM4 hardware counter wrap and is reset only by
`RESET_POSITION` or a power cycle.

Events are emitted only in CUSTOM, only after non-zero movement, and no faster
than `ReportIntervalMs`. Counts accumulated between reports are preserved.

### Consumer Control (`0x02`)

| Offset | Size | Meaning |
|---:|---:|---|
| 0 | 1 | Report ID = `0x02` |
| 1 | 1 | `0x01` Volume Increment; `0x02` Volume Decrement; `0x00` release |

Each media action is a press followed by a zero-valued release. The Consumer
Control usages are standard Volume Increment `0xE9` and Volume Decrement
`0xEA`; the low two bits in the report select the corresponding usage.

### Command request (`0x04`)

The command is sent to the device in a 64-byte HID Output report:

| Offset | Size | Type | Field |
|---:|---:|---|---|
| 0 | 1 | uint8 | Report ID = `0x04` |
| 1 | 2 | uint16 | Protocol version = 1 |
| 3 | 1 | uint8 | Command ID |
| 4 | 2 | uint16 | Host request ID |
| 6 | 1 | uint8 | Payload length, 0..56 |
| 7 | 56 | bytes | Payload then zero padding |
| 63 | 1 | uint8 | CRC-8/ATM over offsets 1..62 |

CRC-8/ATM uses polynomial `0x07`, initial value 0, no reflection, and no final
XOR. The Report ID is excluded from the CRC. Reserved padding bytes should be
zero. The firmware validates the Report ID, version, length, values, and CRC
before applying a command.

### Command response (`0x03`)

Responses and asynchronous profile-change notifications use a 64-byte Input
report:

| Offset | Size | Type | Field |
|---:|---:|---|---|
| 0 | 1 | uint8 | Report ID = `0x03` |
| 1 | 2 | uint16 | Protocol version = 1 |
| 3 | 1 | uint8 | Echoed command ID; `0x80` means profile-change notification |
| 4 | 1 | uint8 | Status code |
| 5 | 2 | uint16 | Request ID; notifications use zero |
| 7 | 1 | uint8 | Payload length, 0..55 |
| 8 | 55 | bytes | Payload then zero padding |
| 63 | 1 | uint8 | CRC-8/ATM over offsets 1..62 |

## Commands

Command IDs are stable and new commands should use unused IDs.

| ID | Name | Request payload | Success response payload |
|---:|---|---|---|
| `0x01` | `GET_DEVICE_INFO` | Empty | 18 bytes: firmware major, minor, native resolution uint16, Flash KB uint16, 12-byte UID |
| `0x02` | `GET_CONFIG` | Empty | 16-byte configuration listed below |
| `0x03` | `SET_CONFIG` | 12-byte writable configuration | Empty; updates RAM only |
| `0x04` | `SAVE_CONFIG` | Empty | Empty; writes the current configuration to Flash |
| `0x05` | `RESET_CONFIG` | Empty | Empty; restores defaults in RAM only |
| `0x06` | `GET_STATUS` | Empty | 14 bytes: profile, button, position int64, dropped event count uint32 |
| `0x07` | `GET_ACTIVE_PROFILE` | Empty | One byte: profile |
| `0x08` | `SET_ACTIVE_PROFILE` | One byte: profile | Empty |
| `0x09` | `GET_POSITION` | Empty | Signed position int64 |
| `0x0A` | `RESET_POSITION` | Empty | Empty |
| `0x0B` | `PING` | 0..55 bytes | Echo of request payload |

The first byte of a response is the status code in the response header, not in
the payload. Status values:

| Value | Meaning |
|---:|---|
| `0` | Success |
| `1` | Bad report ID or CRC |
| `2` | Unsupported protocol version |
| `3` | Invalid payload length |
| `4` | Unknown command |
| `5` | Invalid parameter value |
| `6` | Flash storage failure |
| `7` | Command queue full; retry the request |

### Configuration payloads

`GET_CONFIG` returns this 16-byte payload:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 2 | ProtocolVersion, uint16, read-only |
| 2 | 2 | NativeResolution, uint16, read-only, 2400 |
| 4 | 2 | ResolutionDivider, uint16 |
| 6 | 2 | MediaResolutionDivider, uint16 |
| 8 | 1 | InvertDirection, uint8 boolean |
| 9 | 2 | ReportIntervalMs, uint16 |
| 11 | 1 | AccelerationEnabled, uint8 boolean |
| 12 | 1 | AccelerationFactor, uint8 |
| 13 | 1 | MediaAccelerationEnabled, uint8 boolean |
| 14 | 1 | MediaAccelerationFactor, uint8 |
| 15 | 1 | ActiveProfile, uint8 |

`SET_CONFIG` contains only the 12 writable bytes, in this order:
ResolutionDivider (uint16), MediaResolutionDivider (uint16), InvertDirection
(uint8), ReportIntervalMs (uint16), AccelerationEnabled (uint8),
AccelerationFactor (uint8), MediaAccelerationEnabled (uint8),
MediaAccelerationFactor (uint8), ActiveProfile (uint8).

Defaults are divider 1, media divider 100, direction inverted, 5 ms event
interval, both acceleration options disabled, both factors 2, and CUSTOM
profile. Dividers accept any integer from 1 through 24000. Report interval is
1..50 ms; acceleration factors are 1..8; booleans must be 0 or 1; profiles
must be 0 or 1. Read-only fields are omitted from SET_CONFIG and cannot be
changed.

`RESET_CONFIG` and `SET_CONFIG` affect RAM only. `SAVE_CONFIG` persists the
current writable settings. The active profile is never stored, so boot always
starts in CUSTOM. The firmware alternates CRC-checked records between Flash
sectors 6 and 7 at `0x08040000` and `0x08060000`; the application linker
reserves these sectors. A new valid record is committed before the previous
record is erased on a later save.

## Scaling and acceleration

TIM4 runs in hardware encoder mode TI12 (quadrature x4). Its 16-bit count is
sampled at 1 ms intervals and converted to signed deltas across overflow and
underflow. `NativeResolution` is 2400 counts/revolution. The system uses the
common Black Pill 25 MHz external crystal to derive 84 MHz system and 48 MHz
USB clocks.

Each profile has an independent signed remainder accumulator:

```text
accumulator += RawDelta * multiplier
ScaledDelta = accumulator / divider
accumulator -= ScaledDelta * divider
```

Integer division truncates toward zero; the signed remainder is retained, so
slow motion is not lost between samples. CUSTOM uses `ResolutionDivider`;
MEDIA uses `MediaResolutionDivider`. For example, a MEDIA divider of 100 gives
24 steps per revolution (15 degrees per volume action).

The speed unit is RPM. Firmware estimates speed from the most recent non-zero
sample as `abs(delta) * 60000 / (2400 * elapsed_ms)` and resets it to zero
after 500 ms without movement. When acceleration is enabled and estimated
speed is at least 600 RPM, that profile's configured factor multiplies input
counts before division. Below the threshold the multiplier is 1. Acceleration
does not change RawDelta or Position. It is disabled by default.

## Profile behavior

Both top-level collections stay present; switching profiles does not change
USB descriptors or enumerate the device again. Only rotation output changes:
CUSTOM reports encoder events; MEDIA sends Consumer Control volume actions.
Configuration commands and status responses continue in either profile.
Changing profile clears accumulated/scaled motion and queued stale events, and
sends a release report for any active media usage. The button is debounced for
30 ms and generates one toggle per press.

## HEX examples

`GET_CONFIG`, request ID `0x1234`, no payload (64 bytes):

```text
04 01 00 02 34 12 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 F1
```

Successful default configuration response (64 bytes; same request ID):

```text
03 01 00 02 00 34 12 10 01 00 60 09 01 00 64 00 01 05 00 00 02 00 02 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 78
```

Encoder event example: sequence 1, raw and scaled delta +100, position +100,
speed 25 RPM, button released, CUSTOM:

```text
01 01 00 64 00 00 00 64 00 00 00 64 00 00 00 00 00 00 00 19 00 00 00
```

Consumer volume-increment press and release:

```text
02 01
02 00
```

## Windows / HidSharp example

Use the custom top-level collection, not the Consumer Control collection.
HidSharp reports the HID Report ID as byte zero in each input/output buffer.
Write the complete 64-byte request (including ID `0x04`) and read the complete
64-byte response (including ID `0x03`):

```csharp
var device = DeviceList.Local.GetHidDevices(0x1209, 0x0002)
    .FirstOrDefault(d => d.GetReportDescriptor().OutputReports
        .Any(report => report.ReportID == 0x04));
if (device is null || !device.TryOpen(out HidStream stream))
    throw new InvalidOperationException("Custom HID collection (Output Report ID 04) not found.");

byte[] request = new byte[64];
request[0] = 0x04; // Report ID
request[1] = 0x01; // protocol version, little-endian
request[3] = 0x02; // GET_CONFIG
request[4] = 0x01; // request ID, little-endian
request[6] = 0x00; // payload length
request[63] = Crc8(request.AsSpan(1, 62));
stream.Write(request, 0, request.Length);

byte[] response = new byte[device.GetMaxInputReportLength()];
int count = stream.Read(response, 0, response.Length);
// response[0] is Report ID 0x03; payload begins at offset 8.
```

`Crc8` in the sample above is CRC-8/ATM as specified earlier. Real clients
should match response request IDs and ignore/handle unsolicited profile
notifications (`command ID 0x80`, request ID zero) while waiting.

