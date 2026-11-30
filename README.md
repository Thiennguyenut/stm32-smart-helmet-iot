<div align="center">

# 🪖 Smart Helmet — Mũ bảo hiểm thông minh

**Firmware STM32F103C8T6 (Blue Pill) phát hiện ngã / va chạm, khói, đo nhịp tim và gửi toàn bộ thông số lên app Blynk IoT qua Wi-Fi**

![MCU](https://img.shields.io/badge/MCU-STM32F103C8T6-03234B?logo=stmicroelectronics&logoColor=white)
![Language](https://img.shields.io/badge/C11-bare--metal%20%2B%20HAL-A8B9CC?logo=c&logoColor=white)
![Toolchain](https://img.shields.io/badge/ARM%20GCC-14.2-0091BD?logo=arm&logoColor=white)
![Build](https://img.shields.io/badge/build-CMake%20%2B%20Ninja-064F8C?logo=cmake&logoColor=white)
![IoT](https://img.shields.io/badge/IoT-Blynk%20%2B%20ESP--01-23C48E)
![Tests](https://img.shields.io/badge/host%20tests-125%20checks%20passing-brightgreen)
![License](https://img.shields.io/badge/license-Apache--2.0-blue)

[Tính năng](#-tính-năng) •
[Kiến trúc](#-kiến-trúc) •
[Bắt đầu nhanh](#-bắt-đầu-nhanh) •
[Blynk](#-thiết-lập-app-blynk-iot) •
[Demo](#-kịch-bản-demo) •
[Thuật toán](#-thuật-toán) •
[Kiểm thử](#-kiểm-thử) •
[Tài liệu](#-tài-liệu)

</div>

---

Bài tập lớn môn **Hệ thống nhúng**. Mũ đọc 4 cảm biến, tự quyết định mức cảnh báo, báo động tại chỗ bằng LED và đẩy dữ liệu lên điện thoại qua **app Blynk IoT**. Khi có ngã hoặc khói, điện thoại nhận **thông báo đẩy**.

> [!NOTE]
> **Đã chạy trên mạch thật (01/12/2026):** Blynk online liên tục, không rớt kết nối; nhịp tim 71–75 bpm, SpO2 97–99%; nút giả lập ngã trên app hoạt động.
> **Chưa thử:** ngã / va chạm thật và báo khói thật. Chi tiết ở [Kiểm thử](#-kiểm-thử).

## ✨ Tính năng

| | Chức năng | Cảm biến | Trên mạch thật |
|:-:|---|---|:-:|
| 🤕 | **Phát hiện ngã** theo 3 giai đoạn: rơi → chạm đất → nằm nghiêng bất động | MPU6050 | ⏳ chưa thử ngã thật |
| 💥 | **Phát hiện va chạm mạnh** (≥ 4 g kèm thay đổi đột ngột, hoặc quay rất nhanh) | MPU6050 | ⏳ chưa thử |
| ❤️ | **Nhịp tim và SpO2** (ước lượng phục vụ học tập), tự chỉnh dòng LED | MAX30102 | ✅ |
| 🔥 | **Cảnh báo khói / khí gas** có tự sấy nóng và hiệu chuẩn đường nền | MQ-2 | ✅ đọc số · ⏳ chưa thử khói thật |
| 🌡️ | **Nhiệt độ, độ ẩm** trong mũ | DHT11 | ✅ |
| 📱 | **App Blynk IoT**: 6 số liệu, thông báo đẩy khi ngã / khói, nút giả lập ngã | ESP-01 | ✅ |
| 🚨 | **Báo động tại chỗ** bằng LED, vẫn chạy khi mất mạng | LED | ✅ (LED trên Blue Pill) |
| 🛡️ | **Tự phục hồi**: watchdog 2,5 s, cảm biến lỗi tự khởi tạo lại, Wi-Fi / TCP tự kết nối lại | — | ✅ |

## 🧭 Kiến trúc

Không dùng RTOS: 8 tác vụ ngắn chạy theo chu kỳ riêng (lập lịch hợp tác), **không tác vụ nào đứng chờ**. Các tác vụ không gọi nhau, chỉ trao đổi dữ liệu qua một bản ghi dùng chung `g_app`.

```mermaid
flowchart LR
    MPU[MPU6050<br/>I2C1] -->|10 ms| G[(g_app)]
    MAX[MAX30102<br/>I2C2] -->|10 ms| G
    DHT[DHT11<br/>PA8] -->|2,2 s| G
    MQ[MQ-2<br/>ADC PA0] -->|100 ms| G
    G -->|20 ms| AL{{alarm_evaluate}} --> LED[LED cảnh báo]
    G -->|1 s| CL[cloud_task<br/>chọn số liệu cần gửi] --> ESP[ESP-01<br/>UART2 + DMA] <--> BL[(Blynk Cloud)] <--> APP[📱 App Blynk IoT]
    ESP -->|nút V6| CMD[app_command] --> G
```

| Tầng | Thư mục | Vai trò |
|---|---|---|
| Ứng dụng | [`src/app/`](src/app) | Quyết định cảnh báo, thuật toán MQ-2 / nhịp tim, chọn dữ liệu gửi Blynk. Không đụng thanh ghi phần cứng nên test được trên PC |
| Driver | [`src/drivers/`](src/drivers) | MPU6050, MAX30102, DHT11, máy trạng thái ESP-AT, giao thức Blynk |
| Nền tảng | [`src/platform/`](src/platform) | Clock 64 MHz, I2C, UART (nhận ESP bằng DMA), ADC, watchdog |
| Cấu hình | [`config/`](config) | Ngưỡng, thời gian, chân Blynk; Wi-Fi / token nằm trong file private |

## 🔌 Phần cứng

Mạch chính tự thiết kế theo schematic **MainBoard V0.12**.

| Thiết bị | Giao tiếp | Chân STM32 | Ghi chú |
|---|---|---|---|
| MPU6050 (GY-521) | I2C1 100 kHz | PB6 SCL · PB7 SDA | địa chỉ 0x68; ±16 g, ±2000 °/s |
| MAX30102 | I2C2 100 kHz | PB10 SCL · PB11 SDA | địa chỉ 0x57, Part ID 0x15 |
| DHT11 | 1 dây (open-drain) | PA8 | cần pull-up 4,7–10 kΩ lên 3V3 nếu module không có |
| MQ-2 | ADC1_IN0 | PA0 | AO qua cầu chia 10k/15k: `Vadc = 0,6 · Vao` |
| ESP-01 (socket J8) | USART2 115200 | PA2 TX → RX ESP · PA3 RX ← TX ESP | firmware **ESP-AT** gốc, không cần nạp lại; EN, GPIO0 kéo lên 10 kΩ |
| LED ngoài / trong | GPIO | PB12 / PB13 | active high, LED tự nháy |
| LED trên Blue Pill | GPIO | PC13 | nháy nhanh = ngã, nháy chậm = khói, sáng liền = lỗi cảm biến |
| Debug (tùy chọn) | USART1 115200 8N1 | PA9 TX · PA10 RX | log sự kiện + gõ lệnh |
| ST-Link | SWD | PA13 · PA14 | nạp code, đọc trạng thái khi đang chạy |

<details>
<summary><b>Lưu ý phần cứng cần đo trước khi demo</b></summary>

- Pull-up I2C và DHT có sẵn trên module chưa.
- GY-521 cấp 5 V nhưng đường I2C **không** được kéo lên 5 V.
- Nguồn 3V3 (AMS1117) phải chịu được dòng đỉnh ~300 mA của ESP-01 khi phát Wi-Fi.
- MQ-2 cấp 5 V; AO = 5 V thì ADC ≈ 3,0 V. Đo trước khi nối PA0.
- ESP-01 chỉ bắt được Wi-Fi **2,4 GHz**.

</details>

## 🚀 Bắt đầu nhanh

### Cần cài

| Công cụ | Dùng để |
|---|---|
| [ARM GNU Toolchain 14.2](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads) (`arm-none-eabi-gcc` trong PATH) | Biên dịch firmware |
| [CMake ≥ 3.20](https://cmake.org/download/) + [Ninja](https://github.com/ninja-build/ninja/releases) | Build |
| [STM32CubeProgrammer](https://www.st.com/en/development-tools/stm32cubeprog.html) | Nạp qua ST-Link |
| GCC chạy trên PC (vd MSYS2 ucrt64), Python 3 | Tùy chọn: chạy host test, kiểm tra file nạp |

### 1. Tải code và điền Wi-Fi / Blynk

```powershell
git clone https://github.com/Thiennguyenut/smart-helmet-STM32F103C8T6.git
cd smart-helmet-STM32F103C8T6
copy config\user_config.private.example.h config\user_config.private.h
```

Mở `config/user_config.private.h` và điền (lấy Template ID, Auth Token ở bước [thiết lập Blynk](#-thiết-lập-app-blynk-iot)):

```c
#define WIFI_SSID          "TEN_WIFI_2G4"      /* ESP-01 chỉ dùng Wi-Fi 2.4 GHz */
#define WIFI_PASSWORD      "MAT_KHAU_WIFI"
#define BLYNK_TEMPLATE_ID  "TMPLxxxxxxxx"
#define BLYNK_AUTH_TOKEN   "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
#define BLYNK_HOST         "sgp1.blynk.cloud"  /* đúng vùng server của tài khoản */
```

> [!IMPORTANT]
> `user_config.private.h` đã nằm trong `.gitignore`. **Không** ghi mật khẩu / token vào `config/user_config.h`, vì file đó được đưa lên GitHub.

### 2. Build và nạp

Nối ST-Link (SWDIO, SWCLK, GND), BOOT0 = 0, bật nguồn mạch rồi chạy:

```powershell
./tools/build.ps1          # build -> build/bin/smart_helmet.hex
./tools/flash.ps1          # nạp + kiểm tra + reset qua ST-Link
```

| Lệnh | Tác dụng |
|---|---|
| `./tools/build.ps1 -Test` | Build + chạy host test trên PC |
| `./tools/build.ps1 -Clean` | Xóa thư mục build rồi build lại |
| `./tools/build.ps1 -Snapshot` | Build bản **không có** Wi-Fi / token vào `firmware/` (để nộp, chia sẻ) |
| `./tools/max_status.ps1` | Đọc trạng thái MAX30102 / MPU6050 / Blynk qua ST-Link khi mạch đang chạy |

Sau khi nạp: **để mũ đứng yên ~2 s** (hiệu chuẩn gyro). Khoảng 10–20 s sau, thiết bị trên app chuyển **Online**.

> [!TIP]
> File HEX có sẵn trong [`firmware/`](firmware) **không** chứa Wi-Fi / token nên không lên được Blynk. Để demo, hãy nạp bản tự build trong `build/bin/`.

## 📱 Thiết lập app Blynk IoT

Làm trên **blynk.cloud** (máy tính) và app **Blynk IoT** (điện thoại), cùng một tài khoản.

**Datastream** (Virtual Pin, số chân phải khớp [`config/app_config.h`](config/app_config.h)):

| Chân | Tên | Kiểu | Đơn vị | Min – Max | Ý nghĩa |
|:-:|---|---|---|---|---|
| V0 | Temperature | Double | °C | 0 – 60 | nhiệt độ trong mũ |
| V1 | Độ ẩm | Double | % | 0 – 100 | độ ẩm trong mũ |
| V2 | Chi so khoi | Integer | % | 0 – 500 | chỉ số MQ-2: 100 = không khí sạch, ≥ 180 = báo khói |
| V3 | Trang thai nga | Integer | | 0 – 1 | 1 = đang cảnh báo ngã / va chạm |
| V4 | Nhip tim | Integer | bpm | 0 – 220 | 0 = chưa đo được |
| V5 | SpO2 | Integer | % | 0 – 100 | 0 = chưa đo được |
| V6 | Gia lap nga | Integer | | 0 – 1 | **app → mũ**: nút Push, bấm = giả lập ngã |

<details>
<summary><b>Các bước tạo template, event và thiết bị</b></summary>

1. **Developer Zone → My Templates → New Template**: Name `Smart Helmet`, Hardware **ESP8266**, Connection **WiFi**.
2. Tab **Datastreams**: tạo 7 Virtual Pin như bảng trên.
3. Tab **Events**: tạo `fall_alarm` (Critical) và `smoke_alarm` (Warning), bật **Notifications** để điện thoại hiện thông báo.
4. Tab **Web Dashboard** (trên điện thoại: mở thiết bị → biểu tượng cờ lê): Gauge cho V0, V1, V2, V4, V5; LED hoặc Value Display cho V3; Button (Push) cho V6. **Save**.
5. **Devices → New Device → From template → Smart Helmet** → **Device Info**: chép `BLYNK_TEMPLATE_ID` và `BLYNK_AUTH_TOKEN` vào file private.
6. Vùng server xem ở góc dưới bên phải trang blynk.cloud (vd **SGP1** → `sgp1.blynk.cloud`). Sai vùng thì server báo token không hợp lệ.

**Datastream tùy chọn** (đang tắt; muốn dùng thì tạo datastream rồi đổi `-1` trong `config/app_config.h` thành số chân): `BLYNK_PIN_PITCH`, `BLYNK_PIN_ROLL` (góc, Double), `BLYNK_PIN_ALARM` (mã cảnh báo 0–3), `BLYNK_PIN_STATUS` (trạng thái dạng chữ), `BLYNK_PIN_LED` (Switch), `BLYNK_PIN_SIM_SMOKE`, `BLYNK_PIN_CLEAR` (Button Push).

**Giới hạn tin nhắn:** gói free giới hạn số tin mỗi tháng, mỗi lần ghi một datastream là 1 tin. Firmware chỉ gửi khi giá trị đổi đáng kể (tối đa 1 lần / 2 s mỗi datastream), gửi lại mỗi 60 s, cảnh báo thì gửi ngay. Chỉnh bằng `APP_CLOUD_MIN_INTERVAL_MS`, `APP_CLOUD_REFRESH_MS`.

</details>

## 🎬 Kịch bản demo

1. **Bật nguồn, để mũ đứng yên ~2 s.**
2. Sau 10–20 s, app hiện **Online**: V0, V1 có số ngay; V2 có số sau ~25 s (MQ-2 sấy nóng 20 s ở chế độ demo).
3. **Đặt đầu ngón tay nhẹ, giữ yên** lên MAX30102 → sau 5–10 s V4 (nhịp tim), V5 (SpO2) có số.
4. **Bấm nút V6** trên app → LED nháy, **V3 = 1**, điện thoại nhận thông báo `fall_alarm` → 15 s sau tự về 0.
5. **Tắt Wi-Fi:** mũ vẫn báo động bằng LED; app hiện Offline; bật lại Wi-Fi thì tự kết nối và gửi lại toàn bộ số liệu.

**Mức cảnh báo** (ưu tiên từ trên xuống):

| Mã | Khi nào | LED ngoài | LED trong | Thông báo |
|:-:|---|:-:|:-:|---|
| 1 · Ngã / va chạm | ngã, va chạm, hoặc nút V6; giữ 15 s | 🔴 | 🔴 | `fall_alarm` |
| 2 · Khói | chỉ số MQ ≥ 180 liên tiếp 0,3 s; giữ 5 s; tắt khi ≤ 130 liên tiếp 1 s | 🔴 | ⚫ | `smoke_alarm` |
| 3 · Lỗi cảm biến | một cảm biến mất dữ liệu, hoặc MQ-2 chưa có đường nền | ⚫ | 🔴 | — |
| 0 · Bình thường | — | theo `led_on` / `led_off` | | — |

<details>
<summary><b>Lệnh điều khiển qua USB-UART (UART1, 115200 8N1)</b></summary>

| Lệnh | Tác dụng |
|---|---|
| `sim_fall` | Giả lập ngã (giống nút V6) |
| `sim_smoke` | Giả lập khói → LED ngoài bật 5 s + sự kiện `smoke_alarm` |
| `clear` | Tắt cảnh báo đang giữ (nguy hiểm còn thì báo lại) |
| `led_on` / `led_off` | Bật / tắt LED khi không có cảnh báo |
| `status` | In một lần toàn bộ thông số |
| `help` | Danh sách lệnh |

Thử phát hiện thật một cách an toàn: lắc / nghiêng mạnh cảm biến có kiểm soát; đưa que hương đã tắt lửa lại gần MQ-2. **Không** cho người ngã hay đập mũ mạnh, không dùng gas hay lửa trần.

</details>

## 🧠 Thuật toán

| Khối | Cách làm | Code |
|---|---|---|
| Lập lịch | 8 tác vụ chu kỳ 1 ms – 1 s, so thời gian an toàn khi tick tràn, watchdog 2,5 s | [`main.c`](src/main.c) |
| Cảnh báo | Ưu tiên ngã > khói > lỗi cảm biến; giữ cảnh báo 15 s / 5 s; dữ liệu cũ = cảm biến lỗi | [`app_logic.c`](src/app/app_logic.c) |
| Ngã | Máy trạng thái: rơi ≤ 0,4 g → chạm ≥ 2,5 g trong 500 ms → nằm nghiêng ≥ 65°, bất động 1,5 s | [`mpu6050.c`](src/drivers/mpu6050.c) |
| Tư thế | Bộ lọc Mahony (gyro + gia tốc), tự hiệu chuẩn gyro khi đứng yên 2 s | [`mpu6050.c`](src/drivers/mpu6050.c) |
| Nhịp tim | Cửa sổ 4 s, lọc thông cao, tự tương quan → đỉnh đầu tiên → `HR = 1500 / lag` | [`app_logic.c`](src/app/app_logic.c) |
| SpO2 | `R = (AC/DC)đỏ / (AC/DC)IR`, `SpO2 ≈ 110 − 25R`; chỉ tính khi nhịp đủ mạnh (≥ 0,2 %) | [`app_logic.c`](src/app/app_logic.c) |
| MQ-2 | Lọc EMA, sấy nóng, đường nền, ngưỡng có trễ 180 / 130 | [`app_logic.c`](src/app/app_logic.c) |
| DHT11 | Xung khởi động 20 ms không chặn, giải mã 40 bit theo độ dài xung, checksum | [`dht11.c`](src/drivers/dht11.c) |
| Blynk | ESP-01 làm modem (lệnh AT); STM32 tự nói giao thức nhị phân Blynk; gửi khi đổi đáng kể; kết nối lại nhiều cấp | [`esp8266.c`](src/drivers/esp8266.c), [`cloud.c`](src/app/cloud.c) |

📖 Giải thích chi tiết từng thuật toán, kèm sơ đồ và lần theo code: **[docs/4.HUONG_DAN_DOC_HIEU_THUAT_TOAN.md](docs/4.HUONG_DAN_DOC_HIEU_THUAT_TOAN.md)**

## 🧪 Kiểm thử

**Trên máy tính:** `./tools/build.ps1 -Test` chạy **55 logic checks + 70 driver checks**, thay tầng phần cứng bằng bản giả lập. Bao gồm: ưu tiên cảnh báo, tick tràn, MQ-2, nhịp tim tổng hợp (cả nhịp yếu), MAX30102, MPU6050, DHT11, và cả phiên Blynk với server giả lập: đăng nhập, gửi số liệu, nút từ app, ping, mất TCP, token sai, ESP báo `CLOSED` / `busy`, lỗi UART.

**Trên mạch thật (01/12/2026)**, đọc trạng thái qua ST-Link khi mạch đang chạy:

| Hạng mục | Kết quả |
|---|---|
| Kết nối Blynk (`sgp1`) | ✅ Online > 3 phút, 0 lần kết nối lại, 0 lỗi UART |
| MAX30102 | ✅ HR 71–75 bpm, SpO2 97–99 % (đặt tay nhẹ, yên) |
| DHT11 · MQ-2 | ✅ 30,3 °C · chỉ số 108–139 |
| MPU6050 | ✅ khởi tạo + đọc liên tục · ⏳ chưa thử ngã / va chạm thật |
| Nút giả lập ngã V6 | ✅ V3 = 1 + sự kiện `fall_alarm` → tự về 0 sau 15 s |

Báo cáo đầy đủ, gồm 7 lỗi chỉ lộ ra khi chạy trên mạch và cách sửa: [`docs/verification/VERIFICATION.md`](docs/verification/VERIFICATION.md), [`docs/1.REVIEW_CODE.md`](docs/1.REVIEW_CODE.md) mục 5.

<details>
<summary><b>🔧 Xử lý sự cố</b></summary>

| Hiện tượng | Kiểm tra |
|---|---|
| App báo **Offline** | Wi-Fi phải là 2,4 GHz; SSID / mật khẩu / token / `BLYNK_HOST` trong file private; đã nạp bản `build/bin` chứ không phải `firmware/` |
| Nhịp tim luôn 0 | Đặt tay **nhẹ** và **giữ yên** 5–10 s; ấn mạnh làm mất nhịp, cử động làm cửa sổ 4 s bị loại |
| LED trong sáng liền (lỗi cảm biến) | Sau khi bật phải để mũ đứng yên 2 s; chạy `./tools/max_status.ps1` để xem cảm biến nào lỗi và mã lỗi I2C |
| V2 không có số | MQ-2 cần sấy 20 s (demo) hoặc 180 s (`APP_DEMO_MODE 0`) |

**Log trên UART1** (nếu cắm USB-UART):

| Log | Ý nghĩa |
|---|---|
| `ESP,no SSID or Blynk token` | Chưa tạo / chưa điền `user_config.private.h` |
| `ESP,TCP connected; Blynk login` | Đã vào Wi-Fi và mở được kết nối tới server |
| `BLYNK,online` | Đăng nhập thành công |
| `BLYNK,invalid auth token or wrong server region` | Sai token hoặc sai `BLYNK_HOST` (thử lại sau 60 s) |
| `BLYNK,login timeout` / `connection closed; reconnecting` | Mạng chập chờn, tự kết nối lại |

</details>

## 📂 Cấu trúc thư mục

<details>
<summary><b>Xem cây thư mục</b></summary>

```text
smart-helmet-STM32F103C8T6/
├── CMakeLists.txt              build firmware
├── config/
│   ├── user_config.h           cấu hình chung: server Blynk, APP_DEMO_MODE (KHÔNG ghi mật khẩu ở đây)
│   ├── user_config.private.example.h   mẫu file Wi-Fi + token (chép thành *.private.h)
│   ├── app_config.h            chân Blynk, ngưỡng, thời gian giữ cảnh báo
│   └── stm32f1xx_hal_conf.h    chọn module HAL
├── src/
│   ├── main.c                  bộ lập lịch + tác vụ cảnh báo, nhận lệnh
│   ├── app/                    logic, không phụ thuộc phần cứng
│   │   ├── app_model.h         bản ghi dùng chung g_app
│   │   ├── app_logic.c/.h      cảnh báo, MQ-2, nhịp tim / SpO2
│   │   ├── cloud.c/.h          chọn dữ liệu gửi Blynk, sự kiện, nút trên app
│   │   ├── command.c/.h        lệnh (sim_fall, clear, ...)
│   │   └── sensors.c/.h        nối driver MPU / MQ-2 vào g_app
│   ├── drivers/
│   │   ├── mpu6050.c/.h        Mahony + phát hiện ngã / va chạm
│   │   ├── max30102.c/.h       MAX30102 + tự chỉnh dòng LED
│   │   ├── dht11.c/.h          DHT11 không chặn
│   │   ├── esp8266.c/.h        máy trạng thái ESP-AT + phiên Blynk
│   │   ├── esp_protocol.c/.h   tách phản hồi AT
│   │   └── blynk_protocol.c/.h đóng gói / giải mã bản tin Blynk
│   └── platform/platform.c/.h  clock, I2C, UART + DMA, ADC, watchdog
├── board/                      startup, linker script
├── vendor/                     ST HAL + CMSIS (không sửa)
├── tests/                      host test chạy trên PC + platform giả lập
├── tools/                      build.ps1, flash.ps1, max_status.ps1, verify_firmware.py
├── firmware/                   HEX / BIN / ELF build sẵn (không có Wi-Fi / token)
└── docs/                       báo cáo, lưu đồ thuật toán, kết quả kiểm thử
```

Project không dùng file `.ioc`; khởi tạo phần cứng nằm ở `src/platform/platform.c`. Đừng Generate Code của CubeMX đè lên thư mục này.

</details>

## 📚 Tài liệu

| Tài liệu | Nội dung |
|---|---|
| ⭐ [4. Hướng dẫn đọc hiểu thuật toán](docs/4.HUONG_DAN_DOC_HIEU_THUAT_TOAN.md) | **Đọc đầu tiên**: giải thích toàn bộ code theo luồng dữ liệu |
| [1. Review code](docs/1.REVIEW_CODE.md) | Các lỗi tìm được, mức độ, cách sửa; lỗi phát hiện trên mạch thật |
| [2. Báo cáo review & thuyết minh giải thuật](docs/2.BAO_CAO_REVIEW_CODE_VA_THUYET_MINH_GIAI_THUAT.md) | Báo cáo nộp: bộ nhớ, kiểm thử, công thức |
| [3. Lưu đồ giải thuật](docs/3.LUU_DO_GIAI_THUAT.md) | Lưu đồ từng khối, bảng datastream |
| [Kết quả kiểm thử](docs/verification/VERIFICATION.md) | Build, host test, kiểm tra file nạp, kết quả trên mạch |
| [Nguồn gốc code](docs/THIRD_PARTY.md) | Phần dùng lại, phần sửa, phần viết mới |

## ⚠️ Giới hạn

- Ngưỡng ngã / va chạm là điểm khởi đầu, **chưa hiệu chỉnh** theo vị trí gắn trên mũ thật.
- Nhịp tim / SpO2 là **ước lượng phục vụ học tập, chưa hiệu chuẩn, không dùng cho mục đích y tế**.
- MQ-2 cho chỉ số tương đối so với lúc khởi động, **không phải ppm**. DHT11 đo không khí trong mũ, không phải thân nhiệt.
- Kết nối Blynk không mã hóa (TCP cổng 80, như thư viện Blynk bản không SSL).

## 📄 Giấy phép và nguồn gốc

Phát hành theo **Apache-2.0** ([`LICENSE.upstream`](LICENSE.upstream)). Driver MPU6050 (bộ lọc Mahony, máy trạng thái ngã) và ý tưởng bộ lập lịch được kế thừa và sửa từ [rsecss/helmet](https://github.com/rsecss/helmet). Driver MAX30102, thuật toán nhịp tim / SpO2, ESP-AT và giao thức Blynk được viết mới. ST HAL / CMSIS giữ nguyên giấy phép gốc trong `vendor/`. Chi tiết: [`docs/THIRD_PARTY.md`](docs/THIRD_PARTY.md), [`docs/SOURCE_AUDIT.md`](docs/SOURCE_AUDIT.md).
