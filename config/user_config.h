#ifndef USER_CONFIG_H
#define USER_CONFIG_H
/*
 * Cấu hình của người dùng. Sửa ở đây rồi build lại.
 *
 * Wi-Fi và Blynk: KHÔNG ghi mật khẩu / token vào file này. Hãy tạo file
 * config/user_config.private.h (đã có trong .gitignore) với nội dung:
 *     #define WIFI_SSID          "TEN_WIFI_2G4"
 *     #define WIFI_PASSWORD      "MAT_KHAU"
 *     #define BLYNK_TEMPLATE_ID  "TMPLxxxxxxxx"
 *     #define BLYNK_AUTH_TOKEN   "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
 *     #define BLYNK_HOST         "sgp1.blynk.cloud"
 * File đó được tự động include nếu tồn tại. Mẫu: config/user_config.private.example.h
 */
/* Host test (HELMET_HOST_TEST) dùng thông tin giả, bản nộp (HELMET_PUBLIC_BUILD) để trống:
 * cả hai đều không đọc file của nhóm. */
#if defined(__has_include) && !defined(HELMET_HOST_TEST) && !defined(HELMET_PUBLIC_BUILD)
#if __has_include("user_config.private.h")
#include "user_config.private.h"
#endif
#endif

#ifndef WIFI_SSID
#define WIFI_SSID ""            /* để trống = ESP chỉ kiểm tra lệnh AT, không kết nối Wi-Fi */
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif

/* Blynk IoT: lấy ở blynk.cloud -> Devices -> thiết bị của nhóm -> Device Info. */
#ifndef BLYNK_TEMPLATE_ID
#define BLYNK_TEMPLATE_ID ""
#endif
#ifndef BLYNK_AUTH_TOKEN
#define BLYNK_AUTH_TOKEN ""     /* để trống = không kết nối Blynk */
#endif
/* Server theo vùng của tài khoản (xem góc dưới bên phải trang blynk.cloud):
 * sgp1 (Singapore), fra1, lon1, ny3, blr1. Tài khoản ở Việt Nam thường là sgp1. */
#ifndef BLYNK_HOST
#define BLYNK_HOST "sgp1.blynk.cloud"
#endif
#ifndef BLYNK_PORT
#define BLYNK_PORT 80U          /* TCP không mã hóa, như thư viện Blynk cho ESP8266 */
#endif

/* 1 = chế độ demo: MQ-2 chỉ sấy 20 s để báo khói hoạt động nhanh khi trình diễn.
 * 0 = chế độ thường: sấy 180 s và lấy đường nền 10 s. */
#ifndef APP_DEMO_MODE
#define APP_DEMO_MODE 1
#endif

/* 0 = demo không gắn / không dùng MAX30102: thiếu MAX không gây cảnh báo "lỗi cảm biến"
 * (khi có MAX thì nhịp tim / SpO2 vẫn được gửi bình thường). */
/* 1 = có chức năng GIẢ LẬP nhịp tim / SpO2, điều khiển bằng công tắc V7 trên app Blynk (hoặc lệnh
 * sim_vitals_on / sim_vitals_off): công tắc bật thì gửi giá trị của người bình thường (HR ~70-79
 * bpm, SpO2 ~96-99 %) có nhiễu nhỏ thay cho kết quả đo MAX30102; tắt thì đo thật. Khi khởi động
 * công tắc luôn ở "tắt". Chỉ để trình diễn khi không đo được trên người; nên nói rõ với người xem.
 * Bật chức năng bằng cách thêm vào user_config.private.h:   #define APP_SIM_VITALS 1
 * 0 = không có chức năng giả lập, luôn đo thật (mặc định, bản trên GitHub / firmware/). */
#ifndef APP_SIM_VITALS
#define APP_SIM_VITALS 0
#endif

#ifndef APP_OPTICAL_REQUIRED
#define APP_OPTICAL_REQUIRED 1
#endif
#endif
