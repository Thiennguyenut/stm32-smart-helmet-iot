# Selection for SmartHelmet V0.12 firmware

| MODULE | ORIGINAL FUNCTION | ACTION | REASON |
|---|---|---|---|
| MPU6050 | Mahony orientation, fall/collision detection | MODIFY | Preserve the working algorithm; add identity, bounded bus access, incremental initialization/retry, narrow dependencies. |
| MAX30102 | 18-bit, 6-byte red/IR FIFO; HR/SpO2 | REWRITE | Team hardware is MAX30102 (Part ID 0x15). Driver rewritten from the datasheet with non-blocking reset, read-back verification and OVF-based overflow detection. MAX30100 support removed (team decision). |
| DHT11 | PA8, temperature/humidity | MODIFY | Same protocol/pin; remove 20 ms scheduler blocking and enforce per-edge timeout/checksum. |
| MQ2 | ADC DMA, trend index, approximate ppm | MODIFY | PA0 unchanged; use actual 10k/15k divider, bounded ADC polling and raw/trend telemetry. Unknown module load/calibration does not justify ppm. |
| Scheduler | Cooperative static polling | MODIFY | Keep architecture, replace task list, fix tick wrap comparison and add timing observations. |
| RGB LED / helmet_alarm | Priority red/yellow RGB output | REPLACE | PB12/PB13 enable two self-flashing LEDs. No software color selection or PB14 output. |
| M100PG / protocol / BSP | UART2 4G/cloud and commands | REPLACE | UART2 now drives ESP-01 (ESP-AT firmware kept). The STM32 speaks the Blynk IoT binary protocol over TCP port 80: token login, virtual-pin writes on change, push events, app buttons, ping and multi-level reconnect. |
| ASRPro | UART1 voice input | REMOVE | No voice module; PA9/PA10 now optional debug console. |
| ST7735 / LCD application / font | HUD | REMOVE | Not in selected hardware. |
| TB6612 / motor / fan | PWM motor drive | REMOVE | Not in selected hardware. |
| Buzzer | Earlier target scope | REMOVE | Explicitly removed by user on 04/11/2026. No buzzer driver, task, pin or telemetry field. |
| Complex cloud | Original DTU service | REMOVE | No backend required for minimum local demonstration. |
| CubeMX peripheral init | Original .ioc / 72 MHz HSE | REPLACE | Independent GCC platform init for actual pin map; 64 MHz HSI PLL and 100 kHz I2C are explicit prototype choices. |
| ST HAL / CMSIS | MCU support | KEEP | Copied unchanged with notices. |

Dependency elimination: no `bsp_system.h` include hub is imported. Only the selected
MPU source and its narrow header are imported from APP; other APP modules are not
compiled or packaged. UART1 has no ASR ISR, UART2 has no 4G DMA, no LCD SPI or fan
timer is initialized. SWD PA13/PA14 remains available. Original files are not deleted.

Hardware connection evidence: `docs/verification/schematic-pins.json`, produced from
the user's exact KiCad file using `tools/schematic_audit.py`. This is a connectivity
audit, not electrical-rule checking or proof of correct connector footprints.
