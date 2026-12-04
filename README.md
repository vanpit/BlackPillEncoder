# Universal USB HID Rotary Controller

Bare-metal STM32Cube firmware for a Black Pill carrying an STM32F411xC/E
(512 KB Flash), a 600 PPR incremental encoder, and native USB Full Speed.
The firmware exposes a vendor-defined HID collection for configuration and
encoder events plus a Consumer Control collection for media volume.

The ST-Link identification read confirmed device ID `0x431`, STM32F411xC/E,
512 KB Flash, and Cortex-M4. The PlatformIO board definition is
`blackpill_f411ce` (WeAct Studio BlackPill V2.0). The exact board revision and
package marking were not available from the silicon ID. The WeAct V3.x
onboard user key is used below; check the PCB if using a different Black Pill
variant.

## Connections

| Signal | Black Pill pin | Notes |
|---|---|---|
| Encoder channel A (green) | PB6 / TIM4_CH1 | 10 kOhm pull-up to 3.3 V |
| Encoder channel B (white) | PB7 / TIM4_CH2 | 10 kOhm pull-up to 3.3 V |
| Encoder supply | 5 V | Keep encoder outputs at 3.3 V |
| Encoder ground | GND | Common ground with the MCU |
| USB D- / D+ | PA11 / PA12 | Native USB FS connector |
| Onboard LED | PC13 | Assumed active-low |
| Profile button | PA0 / KEY | Active-low user key with internal pull-up |
| SWD | SWDIO, SWCLK, GND, target voltage | ST-Link V3 |

On the WeAct Black Pill V3.x, the separate user `KEY` button is connected to
PA0. The BOOT0 button is only for selecting the ROM bootloader and is not the
profile button. The PA0 key is active-low and uses the MCU's internal pull-up.
For another board revision, verify its user-key pin and polarity, then adjust
`BUTTON_PIN`, `BUTTON_PORT`, `BUTTON_ACTIVE_HIGH`, `BUTTON_PULL`, and
`BUTTON_GPIO_CLK_ENABLE` in `src/button.c`.

## Build and program

Install PlatformIO Core 6.x and the `ststm32` platform, then from this
directory run:

```powershell
pio run
pio run -t upload
pio debug
```

The project uses the STM32Cube HAL, an 84 MHz system clock from the common
Black Pill 25 MHz HSE crystal, and a 48 MHz USB clock. The linker reserves
Flash sectors 6 and 7 for alternating, CRC-protected configuration records
and limits the application to the first 256 KB. Configuration saves erase
only the inactive reserved sector. A `SAVE_CONFIG` call performs a blocking
sector erase; issue it while the encoder is stopped and allow the USB client
time to receive its response.

To program without PlatformIO, use STM32CubeProgrammer with the ST-Link V3
over SWD and write `.pio/build/blackpill_f411ce/firmware.elf` (or `.hex`).
Do not use a full-chip erase: the reserved sectors contain saved settings.
No Option Bytes or RDP settings are changed by this firmware.

## Operation

- The device boots in `CUSTOM`, regardless of the previous profile.
- A debounced `KEY` button press toggles `CUSTOM` and `MEDIA`; a long hold
  toggles only once.
- In `CUSTOM`, encoder changes are reported over the vendor HID collection.
- In `MEDIA`, encoder changes adjust system volume; the vendor collection
  remains available for configuration.
- The onboard LED is expected to be active-low on PC13: one 80 ms flash per
  second in CUSTOM, two 80 ms flashes per second in MEDIA.
- `InvertDirection` defaults to `true`, reversing the encoder direction from
  the initial wiring assumption.
- `ResolutionDivider` defaults to 1. `MediaResolutionDivider` defaults to
  100, giving 24 volume steps per encoder revolution.
- `SAVE_CONFIG` is the only command that writes settings to Flash. `RESET_CONFIG`
  restores defaults in RAM; follow it with `SAVE_CONFIG` to persist them.

## Custom HID client

The standalone protocol is specified in
[`docs/customhid_porotocol.md`](docs/customhid_porotocol.md). A small
HidSharp console client is in `tools/HidClient`:

```powershell
dotnet run --project tools/HidClient -- info
dotnet run --project tools/HidClient -- config
dotnet run --project tools/HidClient -- status
dotnet run --project tools/HidClient -- set-profile media
dotnet run --project tools/HidClient -- set-media-divider 100
dotnet run --project tools/HidClient -- set-invert true
dotnet run --project tools/HidClient -- save
dotnet run --project tools/HidClient -- watch
```

## Validation status

The firmware builds for the detected STM32F411xC/E target. The current
Windows device list showed the ST-Link but not the Black Pill as a USB device,
so USB enumeration, HID collection visibility, and live encoder/media behavior
have not yet been verified. Connect the Black Pill's USB connector to the
computer in addition to the ST-Link cable to perform those tests.

After connecting USB, verify: both HID collections appear; the vendor HID
accepts `GET_DEVICE_INFO`/`GET_CONFIG`; one button press toggles the LED
pattern/profile; and one clockwise revolution gives 2400 raw counts in CUSTOM
and 24 volume actions in MEDIA. Check direction and the assumed PB2/PC13
mapping against the actual board before using the device unattended.

Run `python tools/validate_protocol.py` to check the descriptor sizes and the
documented HID frame examples without attached hardware.
