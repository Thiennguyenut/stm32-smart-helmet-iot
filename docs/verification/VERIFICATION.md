# Cập nhật 01/12/2026 (chạy thử trên mạch thật)

Cách kiểm tra phần cứng: nạp `build/bin/smart_helmet.hex` (bản có Wi-Fi / token của nhóm) qua ST-Link, rồi đọc biến trong RAM khi mạch đang chạy (`STM32_Programmer_CLI ... mode=HOTPLUG`, script `tools/max_status.ps1`).

| Check | Result |
|---|---|
| ARM-GCC build (-Wall -Wextra -Werror) | PASS — `firmware/`: Flash 33,204 B / 64 KB, RAM 8,464 B / 20 KB (bản demo có Wi-Fi / token: Flash 33,236 B) |
| Host tests | PASS — 55 logic checks + 70 driver checks (`host-tests-log.txt`), gồm phiên Blynk với server giả lập và các tình huống kết nối lại gặp trên mạch |
| `tools/verify_firmware.py` | PASS — `firmware-checks.json` (HEX SHA256 `ed8101d5752ef2089ff11ea1eed71bf4c545eb6776a610009645003b6e2d71b1`) |
| `firmware/` không chứa thông tin nhóm | PASS — build riêng `HELMET_PUBLIC_BUILD`, file BIN không chứa SSID / mật khẩu / token |
| Hardware — MAX30102 | PASS — Part ID 0x15, HR 71–75 bpm, SpO2 97–99% (đặt tay nhẹ, yên); dòng LED tự chỉnh |
| Hardware — MPU6050 | PASS (khởi tạo + đọc) — WHO_AM_I 0x68, không lỗi I2C. **Chưa thử** ngã / va chạm thật |
| Hardware — DHT11, MQ-2 | PASS (đọc + gửi) — V0 = 30,3 °C; V2 = 108–139 (mức nền 100). **Chưa thử** báo khói thật |
| Blynk IoT với server thật (`sgp1`) | PASS — online liên tục > 3 phút, 0 lần kết nối lại, 0 lỗi UART |
| Nút giả lập ngã V6 | PASS — V6 = 1 → V3 = 1 + sự kiện `fall_alarm` (server trả 200) → V3 = 0 sau 15 s |
| LED cảnh báo PB12 / PB13 | Không kiểm tra — nhóm đã tháo LED; LED PC13 trên Blue Pill chớp theo cảnh báo |

Lỗi chỉ lộ ra trên mạch và đã sửa (chi tiết: `docs/1.REVIEW_CODE.md` mục 5, H1–H7): I2C từ chối giao dịch khi cờ BUSY còn bật; ESP-01 giữ kết nối cũ khi STM32 reset (`CLOSED`, `busy`, đổi nhầm baud); bộ đếm lỗi UART bị xóa khi khởi tạo lại; mất byte UART (ORE) do HAL I2C tắt ngắt → UART2 nhận bằng DMA; SpO2 báo sai ~80% khi nhịp yếu; mật khẩu / token nằm trong file công khai.

---

# Cập nhật 21/11/2026 (refactor cho demo)

| Check | Result |
|---|---|
| ARM-GCC build (-Wall -Wextra -Werror) | PASS — Flash 31,316 B / 64 KB, RAM 8,400 B / 20 KB |
| Host tests | PASS — 53 logic checks + 50 driver checks, gồm phiên Blynk với server giả lập |
| Hardware — MAX30102 | PASS (nhóm tự test và báo lại) — cảm biến chạy trên mạch thật |

Thay đổi chính: xem thông số trên app Blynk IoT (bỏ in thông số ra UART / máy nhận TCP), chốt dùng MAX30102 (đã gỡ MAX30100), MPU6050 ±16g (M1), PPG chịu nhiễu (m3), lệnh demo `sim_fall/sim_smoke/clear`,
chế độ demo (MQ-2 warm-up 20 s), MPU đọc burst 14 byte, cây thư mục mới.
Bảng bên dưới là kết quả của bản 04/11/2026, giữ lại để đối chiếu.

---

# Firmware verification — 04/11/2026

Status: software build and host checks PASS. Hardware validation NOT STARTED for
this integrated image. No board was flashed, no COM port was opened, and no
schematic or original upstream file was changed during this implementation.

| Check | Result | Evidence |
|---|---|---|
| Exact schematic MCU connections | PASS | `schematic-pins.json`: 10 expected signal nets matched to symbol pins through wires/labels. Not ERC or footprint verification. |
| ARM-GCC clean configure/build | PASS | GCC 14.2.1, CMake/Ninja, MinSizeRel; `build-log.txt`. No compiler warnings. Application compiles with -Wall -Wextra -Werror -Wformat=2. |
| Flash bound | PASS | 26,992 bytes / 65,536 bytes. |
| Static RAM bound | PASS | 7,432 bytes / 20,480 bytes; linker also reserves 2,048 stack plus 512 margin. |
| Local stack estimates | REVIEWED | GCC .su estimates: telemetry task 616 B, ESP task 496 B, PPG push 472 B; these tasks do not nest. HAL/library/interrupt call chains still require actual stack high-water measurement. |
| Boot/IRQ vectors and Thumb entry | PASS | Reset/SysTick/USART1/USART2 vectors match ELF symbols; stack=0x20005000; `firmware-checks.json`. |
| HEX checksums/Flash bounds/HEX-BIN | PASS | All Intel HEX records checked and matched against BIN. |
| Native pure logic | PASS | 35 checks: priority/hold/tick wrap, LED command cannot mask alarm, MQ warm-up/index/hysteresis, telemetry truncation, AT line/payload separation, malformed frames, synthetic PPG. |
| Native mocked drivers | PASS | 37 checks: MAX wrong ID/registers/FIFO/overflow/backoff/recovery, MPU config/calibration/collision/read failure, DHT valid frame/checksum/no response/bounded timeout, ADC success/error, ESP probe timeout/join/open/send/disconnect. |
| Upstream integrity | PASS | `git status --short` empty at commit aefdb2b8113364f00e1027f8127483dbc317afb4. All 77 vendor files hash-match upstream. |
| Removed feature dependency scan | PASS | None of ASR, M100PG, MAX30102, ST7735, LCD/font, PWM motor, RGB source modules is compiled. No buzzer source or pin assignment. Mentions in documentation are intentional. |
| Original Keil baseline | BLOCKED | Not built in this environment. Independent target build does not substitute for this gate. |
| Sensor raw/HR/SpO2 accuracy | NOT STARTED | Mock/synthetic inputs do not validate the purchased sensors or optical contact. |
| Wi-Fi compatibility / real reconnect | NOT STARTED | Requires ESP-AT firmware and credentials/server. Mocked module responses only. |
| Real timing / soak / power | NOT STARTED | Observe g_tasks timing metrics, supply rails and runtime faults on real hardware. |

The earlier component-test MAX I2C timeout is not declared fixed by this new
firmware. A low bus is handled as a failure with backoff. Missing pull-ups, module
rail problems, connector assembly or ESP boot-strap issues require measurements.

Firmware SHA256 (Intel HEX):

`72de6d29af3d8e24518e69e598116ee92309bd1e80d6c3681b5d541d1faca1c8`

Default image has empty Wi-Fi SSID: AT probe only. Configure locally and rebuild
before a Wi-Fi demonstration. The full ESP command path is compiled and exercised
in host tests with fake credentials, not real account data.
