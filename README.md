# Smart Helmet — firmware STM32F103C8T6 (schematic V0.12)

Mũ bảo hiểm thông minh: phát hiện **ngã / va chạm** (MPU6050), **khói/khí** (MQ-2),
đo **nhiệt độ – độ ẩm** trong mũ (DHT11), **nhịp tim / SpO2** ước lượng (MAX30102), báo động
bằng **2 LED** và đưa toàn bộ thông số lên **app Blynk IoT** trên điện thoại qua **Wi-Fi ESP-01**.

Build: ARM-GCC + CMake + Ninja. Board: Blue Pill. Đã build và test mô phỏng trên máy,
MAX30102 đã được nhóm test chạy trên phần cứng. Phần kết nối Blynk mới chỉ được kiểm thử bằng
server giả lập, **chưa chạy với server Blynk thật** — xem checklist ở mục 8.

## 1. Cây thư mục

```text
smart-helmet-firmware/
├── CMakeLists.txt            build firmware
├── config/
│   ├── user_config.h         ★ cấu hình chung: server Blynk, DEMO_MODE, ...
│   ├── user_config.private.example.h  mẫu file chứa Wi-Fi + token Blynk (chép thành *.private.h)
│   ├── app_config.h          hằng số ứng dụng: chân ảo Blynk, ngưỡng, thời gian giữ cảnh báo
│   └── stm32f1xx_hal_conf.h  chọn module HAL
├── src/
│   ├── main.c                scheduler + các task (alarm, cloud, console)
│   ├── app/                  logic không phụ thuộc phần cứng
│   │   ├── app_model.h       snapshot dữ liệu chung g_app
│   │   ├── app_logic.c/.h    ưu tiên cảnh báo, lọc MQ-2, chuỗi trạng thái, tính HR/SpO2
│   │   ├── cloud.c/.h        chọn dữ liệu gửi lên Blynk, sự kiện thông báo, nút trên app
│   │   ├── command.c/.h      lệnh từ UART1 / nút trên app (led_on, sim_fall, ...)
│   │   └── sensors.c/.h      nối driver MPU/MQ-2 vào g_app
│   ├── drivers/              driver từng thiết bị
│   │   ├── mpu6050.c/.h      Mahony + phát hiện ngã/va chạm (từ repo gốc, đã sửa)
│   │   ├── max30102.c/.h     MAX30102 (nhịp tim / SpO2)
│   │   ├── dht11.c/.h        DHT11 không chặn
│   │   ├── esp8266.c/.h      ESP-AT: vào Wi-Fi, mở TCP, đăng nhập Blynk, gửi/nhận, kết nối lại
│   │   ├── esp_protocol.c/.h parser phản hồi AT
│   │   └── blynk_protocol.c/.h  đóng gói / giải mã bản tin nhị phân của Blynk
│   └── platform/
│       └── platform.c/.h     clock, GPIO, I2C, ADC, UART1 (ngắt), UART2/ESP (nhận bằng DMA), watchdog
├── board/                    startup, linker script, system_stm32f1xx.c
├── cmake/arm-gcc.cmake       toolchain file
├── vendor/                   ST HAL + CMSIS (không sửa)
├── tests/                    host test (gcc trên PC) + fake platform
├── tools/
│   ├── build.ps1             build (+ -Test chạy test, -Snapshot build bản không mật khẩu vào firmware/)
│   ├── flash.ps1             nạp qua ST-Link (STM32CubeProgrammer CLI)
│   ├── max_status.ps1        đọc trạng thái MAX30102 / MPU6050 / Blynk qua ST-Link khi mạch đang chạy
│   ├── verify_firmware.py    kiểm tra ELF/HEX/BIN
│   └── schematic_audit.py    đối chiếu chân từ file KiCad
├── firmware/                 HEX/BIN/ELF build sẵn (cấu hình mặc định: KHÔNG có Wi-Fi / token)
└── docs/                     báo cáo review, lưu đồ thuật toán, nguồn gốc code, verification;
                              4.HUONG_DAN_DOC_HIEU_THUAT_TOAN.md: đọc file này trước để hiểu toàn bộ code
```

## 2. Chân kết nối (theo schematic MainBoard V0.12)

| Thiết bị | Ngoại vi | Chân | Ghi chú |
|---|---|---|---|
| MPU6050 (GY-521) | I2C1 100 kHz | PB6 SCL / PB7 SDA | AD0=GND → 0x68; ±16g, ±2000°/s |
| MAX30102 | I2C2 100 kHz | PB10 SCL / PB11 SDA | 0x57, Part ID 0x15 |
| DHT11 | GPIO open-drain | PA8 | cần pull-up 4.7–10k lên 3V3 nếu module không có |
| MQ-2 | ADC1_IN0 | PA0 | AO qua cầu chia 10k/15k: `Vadc = 0.6·Vao` |
| ESP-01 (socket J8) | USART2 115200 (chỉ thử 9600 khi ESP im lặng); nhận bằng DMA1 kênh 6 | PA2 TX→RX ESP, PA3 RX←TX ESP | firmware **ESP-AT** (giữ nguyên, không cần nạp lại); EN, GPIO0 kéo lên 10k |
| LED ngoài | GPIO | PB12 | active high, LED tự nháy |
| LED trong | GPIO | PB13 | active high, LED tự nháy |
| Debug (tùy chọn) | USART1 115200 8N1 | PA9 TX / PA10 RX | chỉ in log sự kiện + nhận lệnh; **không còn in thông số định kỳ** |
| ST-Link | SWD | PA13 / PA14 | |

Lưu ý phần cứng (cần đo trước khi demo): pull-up I2C/DHT có trên module chưa; GY-521 cấp 5V
nhưng I2C không được kéo lên 5V; nguồn 3V3 (AMS1117) chịu được dòng đỉnh ~300 mA của ESP-01;
MQ-2 cấp 5V, AO=5V → ADC ≈ 3.0V (đo trước khi nối PA0).

## 3. Tạo app trên Blynk IoT

Làm trên **blynk.cloud** (máy tính) và app **Blynk IoT** (điện thoại), cùng một tài khoản.

### 3.1. Template
1. **Developer Zone → My Templates → New Template**: Name `Smart Helmet`,
   Hardware **ESP8266**, Connection **WiFi**.
2. Tab **Datastreams → New Datastream → Virtual Pin**. Firmware hiện khớp template của nhóm
   (6 datastream, số chân phải khớp `config/app_config.h`):

| Chân | Tên trên Blynk | Kiểu | Đơn vị | Min – Max | Firmware gửi |
|---|---|---|---|---|---|
| V0 | Temperature | Double | °C | 0 – 60 | nhiệt độ DHT11, 1 số lẻ |
| V1 | Độ ẩm | Double | % | 0 – 100 | độ ẩm DHT11, 1 số lẻ |
| V2 | Chi so khoi | Integer | % | 0 – 500 | chỉ số MQ-2 (100 = không khí sạch, ≥180 = báo khói); chỉ gửi sau khi sấy xong |
| V3 | Trang thai nga | Integer | | 0 – 1 | 1 = đang cảnh báo ngã / va chạm (giữ 15 s, kể cả lệnh `sim_fall`), 0 = không |
| V4 | Nhip tim | Integer | bpm | 0 – 220 | nhịp tim, 0 = chưa đo được |
| V5 | SpO2 | Integer | % | 0 – 100 | SpO2 làm tròn số nguyên, 0 = chưa đo được |
| V6 | Gia lap nga | Integer | | 0 – 1 | **app → mũ**: widget Button chế độ Push; bấm = lệnh `sim_fall` (V3 = 1, 2 LED bật 15 s) |

   **Tùy chọn** (template chưa có; muốn dùng thì tạo datastream rồi đổi `-1` trong
   `config/app_config.h` thành số chân và build lại): `BLYNK_PIN_PITCH`, `BLYNK_PIN_ROLL` (Double, độ),
   `BLYNK_PIN_ALARM` (Integer 0–3), `BLYNK_PIN_STATUS` (String, trạng thái tiếng Việt),
   `BLYNK_PIN_LED` (Switch), `BLYNK_PIN_SIM_SMOKE`, `BLYNK_PIN_CLEAR` (Button Push).
3. Tab **Events** (để điện thoại hiện thông báo): tạo event code `fall_alarm`
   (type Critical) và `smoke_alarm` (Warning), bật **Notifications**. Firmware đã gửi sẵn hai mã này
   (`BLYNK_EVENT_FALL` / `BLYNK_EVENT_SMOKE` trong `config/app_config.h`; đặt `""` để tắt).
4. Tab **Web Dashboard** (và trên app điện thoại: mở thiết bị → biểu tượng cờ lê để sửa giao diện):
   Gauge cho V0, V1, V2, V4, V5; **LED** hoặc Value Display cho V3; Chart cho V0, V1, V4.
5. **Save**.

### 3.2. Thiết bị
1. **Devices → New Device → From template → Smart Helmet**.
2. Mở thiết bị → **Device Info**: chép `BLYNK_TEMPLATE_ID` và `BLYNK_AUTH_TOKEN`.
3. Xem vùng server ở góc dưới bên phải trang blynk.cloud (vd **SGP1**) → server là
   `sgp1.blynk.cloud`. Sai vùng thì server báo token không hợp lệ.

### 3.3. Điền vào firmware
Mở `config/user_config.private.h` (đã tạo sẵn với giá trị trống; nếu mất thì chép lại từ
`config/user_config.private.example.h`) rồi điền:

```c
#define WIFI_SSID          "TEN_WIFI_2G4"      /* ESP-01 chỉ dùng Wi-Fi 2.4 GHz */
#define WIFI_PASSWORD      "MAT_KHAU_WIFI"
#define BLYNK_TEMPLATE_ID  "TMPLxxxxxxxx"
#define BLYNK_AUTH_TOKEN   "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
#define BLYNK_HOST         "sgp1.blynk.cloud"
```

File này nằm trong `.gitignore` (không đẩy token / mật khẩu lên Git). Sau đó build và nạp lại
(mục 4) bằng `./tools/build.ps1`: script tự biên dịch lại khi file này mới hơn HEX. Nếu xóa
file này thì build bằng `./tools/build.ps1 -Clean`. Bản để nạp demo là `build/bin/smart_helmet.hex`
(có Wi-Fi / token). HEX trong `firmware/` (thư mục để nộp) **không** có Wi-Fi / token nên không lên
Blynk được: `-Snapshot` build riêng vào `build-public/` mà không đọc file private, kiểm tra file BIN
không chứa mật khẩu / token rồi mới chép sang `firmware/`. **Không** ghi mật khẩu / token vào
`config/user_config.h` (file đó được nộp cùng source).

### 3.4. Giới hạn tin nhắn
Mỗi lần ghi một datastream là 1 tin nhắn; gói free có hạn mức tin nhắn mỗi tháng (xem mục
Billing trên blynk.cloud). Firmware chỉ gửi một datastream khi giá trị đổi đáng kể (tối đa
1 lần / 2 s mỗi datastream) và gửi lại mỗi 60 s; cảnh báo gửi ngay. Chỉnh trong
`config/app_config.h` (`APP_CLOUD_MIN_INTERVAL_MS`, `APP_CLOUD_REFRESH_MS`). Tắt mũ khi không dùng.

## 4. Build và nạp

```powershell
./tools/build.ps1            # -> build/bin/smart_helmet.hex
./tools/build.ps1 -Test      # build + chạy host tests (cần gcc native, vd. MSYS2 ucrt64)
./tools/flash.ps1            # BOOT0=0, nối ST-Link SWD, nạp + verify + reset
```

Clock: HSI/2 × 16 = 64 MHz (không phụ thuộc thạch anh ngoài). Project không dùng file `.ioc`;
init phần cứng nằm ở `src/platform/platform.c` — đừng Generate Code của CubeMX đè lên thư mục này.

Cấu hình khác trong `config/user_config.h`:

| Macro | Mặc định | Ý nghĩa |
|---|---|---|
| `APP_DEMO_MODE` | `1` | MQ-2 warm-up 20 s + baseline 5 s (0 = 180 s + 10 s) |
| `APP_OPTICAL_REQUIRED` | `1` | `0` nếu demo không gắn MAX → thiếu MAX không báo "lỗi cảm biến" |
| `BLYNK_HOST` | `sgp1.blynk.cloud` | server theo vùng tài khoản |

## 5. Kịch bản demo

1. **Bật nguồn, để mũ nằm yên ~2 s** (hiệu chuẩn gyro).
2. Sau ~10–20 s (vào Wi-Fi + đăng nhập), thiết bị trên app Blynk chuyển **Online** và các
   gauge bắt đầu có số. V2 (khói) chỉ có số sau ~25 s (MQ-2 sấy + lấy đường nền).
3. Trình diễn cảnh báo bằng nút V6 trên app, hoặc bằng lệnh trên UART1 (cắm USB-UART). Các lệnh
   còn lại chỉ có nút trên app nếu đã tạo chân tùy chọn (mục 3.1):

| Nút app / lệnh UART | Tác dụng |
|---|---|
| **V6** / `sim_fall` | giả lập ngã → cả 2 LED bật 15 s, **V3 = 1 trên app** + sự kiện `fall_alarm`; 15 s sau tự về 0 (đã thử trên mạch) |
| (tùy chọn) / `sim_smoke` | giả lập khói → LED ngoài bật 5 s (+ sự kiện `smoke_alarm`) |
| (tùy chọn) / `clear` | tắt cảnh báo đang giữ (nếu điều kiện còn thì sẽ báo lại) |
| (tùy chọn) / `led_on`, `led_off` | bật/tắt LED khi không có cảnh báo |
| — / `status` | in một lần toàn bộ thông số ra UART (để debug) |
| — / `help` | in danh sách lệnh |

   Phát hiện thật: lắc / nghiêng mạnh cảm biến có kiểm soát (va chạm: gia tốc ≥4g kèm tăng vọt
   ≥2.5g trong 10 ms, hoặc gyro rất lớn); khói: đưa que hương đã tắt lửa lại gần MQ-2.
   **Không** cho người ngã hay đập mũ mạnh, không dùng gas/lửa trần.
4. Tắt Wi-Fi: mũ vẫn báo động bằng LED tại chỗ; app hiện Offline; bật lại Wi-Fi thì tự kết nối
   và gửi lại toàn bộ thông số.

### Bảng cảnh báo

| Mã cảnh báo (V3 = 1 khi mã 1) | Điều kiện (ưu tiên từ trên xuống) | LED ngoài | LED trong | Thông báo |
|---|---|---|---|---|
| 1 NGÃ / VA CHẠM | ngã hoặc va chạm, giữ 15 s | ON | ON | `fall_alarm` |
| 2 KHÓI | chỉ số MQ ≥180 trong 3 mẫu, giữ 5 s, tắt khi ≤130 trong 10 mẫu | ON | OFF | `smoke_alarm` |
| 3 LỖI CẢM BIẾN | cảm biến mất dữ liệu / MQ chưa có baseline | OFF | ON | — |
| 0 BÌNH THƯỜNG | — | theo `led_on`/`led_off` | theo `led_on`/`led_off` | — |

### Log trên UART1 (nếu có cắm, 115200 8N1) để chẩn đoán kết nối

| Log | Ý nghĩa |
|---|---|
| `ESP,no SSID or Blynk token` | chưa tạo / chưa điền `user_config.private.h` |
| `ESP,TCP connected; Blynk login` | đã vào Wi-Fi và mở được kết nối tới server |
| `BLYNK,online` | đăng nhập thành công, app sẽ hiện Online |
| `BLYNK,invalid auth token or wrong server region` | sai token hoặc sai `BLYNK_HOST` (thử lại sau 60 s) |
| `BLYNK,login timeout` / `connection closed; reconnecting` | mạng chập chờn, tự kết nối lại |

## 6. Thuật toán và giới hạn

| Task | Chu kỳ | Nội dung |
|---|---|---|
| ESP-01 | 1 ms | đọc tối đa 512 byte RX, máy trạng thái AT + phiên Blynk, có deadline, không `HAL_Delay` |
| MAX30102 | 10 ms | đọc FIFO tối đa 16 mẫu; tính HR/SpO2 mỗi 1 s trên cửa sổ 4 s |
| MPU6050 | 10 ms | đọc burst 14 byte, Mahony, ngã (low-g → impact → nằm nghiêng ≥65° 1.5 s), va chạm |
| Alarm | 20 ms | ưu tiên cảnh báo → LED |
| DHT11 | 1 ms (đọc mỗi 2.2 s) | xung start 20 ms trải qua nhiều lần gọi, frame ≤5 ms |
| MQ-2 | 100 ms | EMA α=0.25, index = lọc/baseline×100, hysteresis |
| Console | 10 ms | lệnh UART1 |
| Cloud | 1 s | chọn datastream cần gửi, sự kiện cảnh báo, xử lý nút trên app |

- **Kết nối Blynk:** STM32 dùng ESP-01 (firmware AT) như modem: `AT+CWJAP` vào Wi-Fi,
  `AT+CIPSTART` mở TCP tới `BLYNK_HOST:80`, rồi tự nói giao thức nhị phân của Blynk
  (giống thư viện Blynk cho ESP8266 không SSL): đăng nhập bằng auth token, ghi chân ảo `vw`,
  ping giữ kết nối mỗi 10 s khi không có gì để gửi, nhận lệnh `vw` từ app. Kết nối TCP mất thì
  chỉ mở lại TCP; 3 lần liền không được thì vào lại Wi-Fi từ đầu. ESP-01 không bị reset theo
  STM32 nên có thể còn giữ kết nối cũ: `CLOSED` lúc đang vào Wi-Fi được bỏ qua, `busy` thì chờ
  1 s rồi gửi lại, chỉ đổi baud khi ESP im lặng hoàn toàn. Kết nối không mã hóa (giống
  thư viện Blynk bản không SSL), token đi dạng rõ trên mạng Wi-Fi.
- UART2 (ESP) nhận bằng DMA: thư viện HAL I2C tắt ngắt ~90 µs khi đọc byte cuối, lâu hơn 1 byte
  UART ở 115200 (87 µs); nhận bằng ngắt sẽ mất byte và làm rớt phiên Blynk.
- Watchdog IWDG ~2.5 s. Mọi thao tác I2C/ADC/UART có timeout; cảm biến lỗi → không gửi số
  đó lên app (giữ số cũ); tự khởi tạo lại sau 2 s.
- HR: tự tương quan tín hiệu IR (25 Hz). SpO2 = `110 − 25·R`, chỉ tính khi nhịp đủ mạnh
  (dao động IR ≥ 0,2% mức nền) — **ước lượng giáo dục, chưa hiệu chuẩn, không dùng cho y tế**.
  Đặt ngón tay nhẹ, giữ yên: ấn mạnh làm nhịp yếu, cử động làm cửa sổ 4 s bị loại (hiện 0).
  MQ-2 là chỉ số xu hướng, **không phải ppm**.
  DHT11 đo không khí trong mũ, không phải thân nhiệt.
- Gia tốc kế ±16g (2048 LSB/g). Ngưỡng ngã: rơi ≤0.4g → chạm ≥2.5g (hoặc tăng ≥1.5g/10 ms) → nằm nghiêng ≥65° 1.5 s.
  Va chạm: ≥4g kèm tăng ≥2.5g/10 ms, hoặc gyro ≥22000 raw. Đây là điểm khởi đầu, **cần hiệu chỉnh trên mũ thật**.
- MAX30102: 1 mẫu nhiễu bị bỏ qua; chỉ khi 10 mẫu liền (0.1 s) ngoài dải mới coi là bỏ tay/tháo mũ.
  Dòng LED tự chỉnh (1–51 mA) để tín hiệu nằm trong 15 000–50 000.

## 7. Kiểm thử trên máy tính

`./tools/build.ps1 -Test` — 55 logic checks + 70 driver checks: ưu tiên cảnh báo, tick wrap,
MQ hysteresis, parser AT, đóng gói / giải mã bản tin Blynk, PPG tổng hợp (cả nhịp yếu: có HR,
không có SpO2), MAX30102, MPU, DHT, và cả phiên Blynk với server giả lập (đăng nhập, gửi datastream,
không gửi lại khi không đổi, nút từ app, sự kiện `fall_alarm`, trả lời ping, tự ping, mất TCP,
token sai, ESP báo `CLOSED`/`busy` lúc đang kết nối, lỗi UART khi online và khi đang chạy lệnh AT).
Kết quả và kiểm tra image: `docs/verification/`.

## 8. Checklist trên phần cứng trước khi demo

1. Đo nguồn 5V/3V3 có tải (lúc ESP-01 phát Wi-Fi), mức idle I2C, điện áp AO MQ-2.
2. Nạp firmware có Wi-Fi + token; UART1 (nếu cắm) có `BLYNK,online`, app hiện Online.
3. MPU: không báo nhầm khi cử động nhẹ; lệnh `sim_fall` bật LED và V3 = 1 trên app trong 15 s.
4. DHT: V0/V1 hợp lý; tháo ra → LED trong bật (lỗi cảm biến), app giữ số cũ; cắm lại → tự đọc lại.
5. MQ-2: sau warm-up V2 quanh 100; que hương → V2 ≥ 180 và LED ngoài bật.
6. MAX: log `MAX30102,ID=0x15,configured`; đặt ngón tay nhẹ, giữ yên → V4/V5 có số sau ~5 s.
   Không có USB-UART thì đọc qua ST-Link: `./tools/max_status.ps1` (in Part ID, mức IR/RED, dòng LED,
   HR/SpO2, trạng thái Blynk và mã lỗi I2C của MAX/MPU).
7. Tắt router 1 phút rồi bật lại: mũ tự Online lại, LED cảnh báo vẫn chạy khi offline.
8. Chạy liên tục ≥30 phút, theo dõi số tin nhắn đã dùng trên blynk.cloud.

## 9. Nguồn gốc code

`docs/SOURCE_AUDIT.md` và `docs/THIRD_PARTY.md`: phần giữ lại từ repo gốc (MPU6050/Mahony,
scheduler), phần sửa và phần viết mới. Giấy phép repo gốc: `LICENSE.upstream`.
Báo cáo review và lưu đồ thuật toán: `docs/1.REVIEW_CODE.md`, `docs/2.BAO_CAO_...md`,
`docs/3.LUU_DO_GIAI_THUAT.md`.
