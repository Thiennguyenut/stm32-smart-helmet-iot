#ifndef APP_MODEL_H
#define APP_MODEL_H
/* Bản ghi dùng chung chứa dữ liệu mọi cảm biến và trạng thái cảnh báo (biến toàn cục g_app). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    bool valid;
    uint32_t updated_ms;
    uint32_t errors;
} sensor_health_t;

enum { ALARM_NONE = 0U, ALARM_MOTION = 1U, ALARM_SMOKE = 2U, ALARM_FAULT = 3U };

typedef struct {
    sensor_health_t motion, optical, environment, gas;
    /* DHT11 */
    int16_t temp_x10;
    uint16_t humidity_x10;
    /* MPU6050 */
    int16_t pitch_x10, roll_x10, yaw_x10;
    uint16_t accel_norm, gyro_norm;
    bool fall, collision;
    /* MAX30102 */
    uint8_t max_part;               /* 0x15 khi đã cấu hình, 0 khi chưa nhận chip */
    uint8_t max_led_red, max_led_ir;  /* dòng LED hiện tại (× 0.2 mA), do AGC chỉnh */
    /* Chẩn đoán lần khởi tạo hỏng gần nhất (đọc bằng tools/max_status.ps1 qua ST-Link).
       step: 1 = khởi tạo bus lỗi, 2 = không trả lời ACK, 3 = đọc mã chip lỗi, 4 = sai mã chip,
             5 = ghi lệnh reset lỗi, 6 = reset quá lâu, 7 = cấu hình thanh ghi lỗi. 0 = chưa hỏng. */
    uint8_t max_diag_step, max_diag_value, mpu_diag_step, mpu_diag_value;
    uint32_t max_diag_i2c_err, mpu_diag_i2c_err;   /* HAL ErrorCode lúc hỏng */
    uint16_t ir_raw, red_raw, hr, spo2_x10;
    bool finger, hr_valid, spo2_valid;
    uint32_t optical_samples, fifo_overflows;
    /* MQ-2 */
    uint16_t mq_raw, mq_mv, mq_ao_mv, mq_index;
    bool mq_calibrated, smoke;
    /* Cảnh báo / đầu ra */
    uint8_t alarm;                  /* ALARM_* */
    bool smoke_alarm;               /* đang giữ cảnh báo khói (kể cả khi ngã được ưu tiên hiển thị) */
    bool led_out, led_in, base_led;
    /* Yêu cầu từ lệnh UART/TCP, được alarm_evaluate() xử lý rồi xóa */
    bool sim_motion_request, sim_smoke_request, clear_request;
    bool sim_vitals;                /* công tắc V7: true = gửi nhịp tim / SpO2 giả lập */
    /* Mạng / chẩn đoán */
    bool wifi_enabled, network_ready;   /* network_ready = đã đăng nhập Blynk */
    uint32_t network_retries, rx_overflows, uart_errors, dropped_logs, cloud_errors;
} app_model_t;
extern app_model_t g_app;

static inline bool time_due(uint32_t now, uint32_t deadline)
{
    return (int32_t)(now - deadline) >= 0;
}
static inline bool sensor_fresh(const sensor_health_t *s, uint32_t now, uint32_t age)
{
    return s->valid && (uint32_t)(now - s->updated_ms) <= age;
}
#endif
