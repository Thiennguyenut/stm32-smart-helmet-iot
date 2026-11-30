!(image.png)# Reuse and attribution

Reference: https://github.com/rsecss/helmet

Inspected local commit: `aefdb2b8113364f00e1027f8127483dbc317afb4`.

The original repository remains unmodified. Its Keil/ARM Compiler 5 baseline has
not been built in this environment. This independently linked GCC adaptation's
build result must not be presented as a baseline PASS of that original project.

| Content | Classification | Explanation |
|---|---|---|
| `vendor/Drivers/` | REUSED | ST HAL / Arm and ST CMSIS, copied unchanged from the earlier component kit, which copied this upstream commit. Preserve every vendor license and header. |
| `board/system_stm32f1xx.c` | REUSED | ST system support from upstream, unchanged. |
| `src/drivers/mpu6050.c/.h` | MODIFIED | Original Mahony, vector magnitude, stationary calibration, low-g/impact/posture fall state machine and collision thresholds retained. Dependencies narrowed, bus helpers substituted, WHO_AM_I checked, reset/retry made incremental, blocking startup calibration removed, elapsed filter dt and asin clamp added. |
| `src/main.c` scheduling | MODIFIED design | Static cooperative polling structure from `APP/scheduler.c`, rewritten with rollover-safe subtraction, revised task set and execution metrics. |
| `src/app/app_logic.c` alarm/gas logic | MODIFIED design | Original priority/hold concept and MQ trend hysteresis retained; rewritten for two independent self-flashing LEDs, actual ADC divider, warm-up and validity. No RGB hardware or uncalibrated ppm fitting. |
| `src/drivers/max30102.c` | NEWLY IMPLEMENTED | MAX30102 driver from the official datasheet; Part ID 0x15 checked, non-blocking reset, read-back verified configuration. |
| PPG estimation in `src/app/app_logic.c` | NEWLY IMPLEMENTED | Windowed correlation HR and ratio-of-RMS educational SpO2 estimate. Original MAX30102 lookup table/FIR implementation is not copied. No medical or measured accuracy claim. |
| `src/drivers/esp8266.c`, `src/drivers/esp_protocol.c` | NEWLY IMPLEMENTED | ESP-AT state machine replacing the 4G driver. |
| `src/platform/platform.c`, `src/app/sensors.c` | NEWLY IMPLEMENTED / adapted from component kit | Minimal HAL platform, UART rings, DHT timing and ADC service. No generated CubeMX source is claimed. |
| Startup, linker, tools, tests | MODIFIED / NEWLY IMPLEMENTED | Adapted from the separate component kit; USART1 vector added and linked image verification extended. |

Root source license is preserved in `LICENSE.upstream` (Apache-2.0). Modified
upstream MPU files are explicitly marked. Vendor components retain their own
notices in `vendor/Drivers/**/LICENSE.txt`. Newly implemented files are provided
under Apache-2.0 as well; preserve this provenance document with redistribution.

Report the reused, modified and newly implemented work separately. This project
does not establish compliance with an instructor's reuse policy by itself.

Primary technical references:

- MAX30102: https://www.analog.com/media/en/technical-documentation/data-sheets/MAX30102.pdf
- STM32F103x8/xB: https://www.st.com/resource/en/datasheet/stm32f103c8.pdf
- STM32F1 errata: https://www.st.com/resource/en/errata_sheet/es096-stm32f101x8b-stm32f102x8b-and-stm32f103x8b-mediumdensity-device-limitations-stmicroelectronics.pdf
- ESP-AT TCP: https://docs.espressif.com/projects/esp-at/en/release-v2.2.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html
