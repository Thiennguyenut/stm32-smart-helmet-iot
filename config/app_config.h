#ifndef APP_CONFIG_H
#define APP_CONFIG_H
/* Hằng số của ứng dụng. Các lựa chọn theo từng board nằm trong user_config.h. */
#include "user_config.h"

/* ---- Blynk IoT ----
 * Chân ảo (Virtual Pin) cho từng datastream, khớp template "Smart Helmet" của nhóm trên
 * blynk.cloud. Đặt -1 = không gửi (chưa tạo datastream đó). Muốn thêm: tạo datastream trên
 * blynk.cloud rồi đổi -1 thành số chân tương ứng và build lại. */
#ifndef BLYNK_PIN_TEMP
#define BLYNK_PIN_TEMP      0    /* Temperature: nhiệt độ trong mũ (°C, Double) */
#endif
#ifndef BLYNK_PIN_HUMIDITY
#define BLYNK_PIN_HUMIDITY  1    /* Độ ẩm (%, Double) */
#endif
#ifndef BLYNK_PIN_GAS
#define BLYNK_PIN_GAS       2    /* Chi so khoi: MQ-2 (%, Integer, 100 = không khí sạch) */
#endif
#ifndef BLYNK_PIN_FALL
#define BLYNK_PIN_FALL      3    /* Trang thai nga: 1 = đang cảnh báo ngã / va chạm (kể cả giả lập), 0 = không (Integer) */
#endif
#ifndef BLYNK_PIN_HR
#define BLYNK_PIN_HR        4    /* Nhip tim (bpm, Integer, 0 = chưa đo được) */
#endif
#ifndef BLYNK_PIN_SPO2
#define BLYNK_PIN_SPO2      5    /* SpO2 (%, 0 = chưa đo được) */
#endif
#ifndef BLYNK_PIN_SMOKE
#define BLYNK_PIN_SMOKE     8    /* Canh bao khoi: 1 = đang cảnh báo khói (kể cả giả lập, giữ 5 s), 0 = không (Integer) */
#endif
#ifndef BLYNK_SPO2_DECIMALS
#define BLYNK_SPO2_DECIMALS 0    /* 0 = gửi số nguyên (datastream Integer), 1 = gửi 1 số lẻ (Double) */
#endif
/* Các datastream tùy chọn (-1 = template chưa có, không dùng): */
#ifndef BLYNK_PIN_PITCH
#define BLYNK_PIN_PITCH     -1   /* Góc chúc / ngửa (độ, Double) */
#endif
#ifndef BLYNK_PIN_ROLL
#define BLYNK_PIN_ROLL      -1   /* Góc nghiêng trái / phải (độ, Double) */
#endif
#ifndef BLYNK_PIN_ALARM
#define BLYNK_PIN_ALARM     -1   /* Mã cảnh báo 0..3 (Integer) */
#endif
#ifndef BLYNK_PIN_STATUS
#define BLYNK_PIN_STATUS    -1   /* Trạng thái dạng chữ (String) */
#endif
#ifndef BLYNK_PIN_LED
#define BLYNK_PIN_LED       -1   /* Công tắc LED: app -> mũ, mũ gửi lại trạng thái */
#endif
#ifndef BLYNK_PIN_SIM_FALL
#define BLYNK_PIN_SIM_FALL  6    /* Gia lap nga: nút Push trên app (app -> mũ), bấm = giống lệnh sim_fall */
#endif
/* Công tắc giả lập nhịp tim / SpO2 (Switch trên app, hai chiều): bật = gửi số giả lập,
   tắt = đo thật. Chỉ có khi build với APP_SIM_VITALS = 1 (xem user_config.h). */
#ifndef BLYNK_PIN_SIM_VITALS
#if APP_SIM_VITALS
#define BLYNK_PIN_SIM_VITALS 7
#else
#define BLYNK_PIN_SIM_VITALS -1
#endif
#endif
#ifndef BLYNK_PIN_SIM_SMOKE
#define BLYNK_PIN_SIM_SMOKE -1   /* Nút giả lập khói (app -> mũ) */
#endif
#ifndef BLYNK_PIN_CLEAR
#define BLYNK_PIN_CLEAR     -1   /* Nút tắt cảnh báo (app -> mũ) */
#endif
/* Mã sự kiện (Events) để Blynk gửi thông báo lên điện thoại; phải tạo event cùng mã
 * (Event Code) trong template trên blynk.cloud. "" = không gửi. */
#ifndef BLYNK_EVENT_FALL
#define BLYNK_EVENT_FALL    "fall_alarm"    /* khi bắt đầu cảnh báo ngã / va chạm (kể cả giả lập) */
#endif
#ifndef BLYNK_EVENT_SMOKE
#define BLYNK_EVENT_SMOKE   "smoke_alarm"   /* khi bắt đầu cảnh báo khói */
#endif

/* Giới hạn số tin nhắn: mỗi lần ghi một datastream = 1 tin nhắn (gói free có hạn mức
 * mỗi tháng). Vì vậy chỉ gửi khi giá trị đổi đáng kể, tối đa mỗi datastream 1 lần / 2 s,
 * và gửi lại định kỳ 60 s để app luôn có số mới. Cảnh báo được gửi ngay lập tức. */
#define APP_CLOUD_PERIOD_MS 1000U
#define APP_CLOUD_MIN_INTERVAL_MS 2000U
#define APP_CLOUD_REFRESH_MS 60000U

/* Thời gian giữ cảnh báo (cảnh báo còn bật thêm chừng này sau lần kích hoạt cuối). */
#define APP_MOTION_HOLD_MS 15000U
#define APP_SMOKE_HOLD_MS 5000U

/* Dữ liệu cũ hơn thời gian này bị coi là lỗi cảm biến. */
#define APP_STALE_MOTION_MS 500U
#define APP_STALE_OPTICAL_MS 1500U
#define APP_STALE_ENV_MS 6000U
#define APP_STALE_GAS_MS 1000U

/* MQ-2: sấy nóng, sau đó lấy trung bình đường nền trong không khí sạch (mỗi 100 ms một mẫu). */
#if APP_DEMO_MODE
#define APP_MQ_WARMUP_MS 20000U
#define APP_MQ_CAL_SAMPLES 50U
#else
#define APP_MQ_WARMUP_MS 180000U
#define APP_MQ_CAL_SAMPLES 100U
#endif
#define APP_MQ_ON_INDEX 180U   /* lọc/nền*100 >= 180 trong 3 mẫu -> báo khói */
#define APP_MQ_OFF_INDEX 130U  /* <= 130 trong 10 mẫu -> hết khói */

/* Ngưỡng tín hiệu quang MAX30102 (giá trị sau khi đổi 18 -> 16 bit). */
#define APP_MAX_FINGER_MIN 2000U
#define APP_MAX_SATURATION 65000U
#define APP_MAX_BAD_SAMPLES 10U  /* ngoài dải liên tục 0.1 s -> coi là đã bỏ tay / tháo mũ */
/* Chỉ tính SpO2 khi nhịp đủ mạnh: dao động IR / mức nền >= 0.2%. Nhịp yếu hơn (ấn tay quá
   mạnh, đặt lệch) thì kênh đỏ chủ yếu là nhiễu, tỉ số R bị phồng và SpO2 ra thấp sai (~80%). */
#define APP_SPO2_MIN_PERFUSION 0.002f
/* Dòng LED (đỏ và hồng ngoại) = giá trị × 0.2 mA. Đây là giá trị LÚC KHỞI ĐỘNG; sau đó
   driver tự chỉnh (AGC) cho mức tín hiệu nằm trong [APP_MAX_AGC_LOW, APP_MAX_AGC_HIGH]:
   dòng cố định 0x7F (25.4 mA) làm tín hiệu bão hòa khi áp sát da -> nhịp tim luôn = 0. */
#define APP_MAX30102_LED_PA 0x24U   /* khoảng 7.2 mA lúc khởi động */
#define APP_MAX_AGC_LOW     15000U  /* tín hiệu (16 bit) thấp hơn mức này mà có tiếp xúc -> tăng dòng */
#define APP_MAX_AGC_HIGH    50000U  /* cao hơn mức này (gần bão hòa) -> giảm dòng */
#define APP_MAX_LED_MIN     0x05U   /* 1 mA */
#define APP_MAX_LED_MAX     0xFFU   /* 51 mA */

#endif
