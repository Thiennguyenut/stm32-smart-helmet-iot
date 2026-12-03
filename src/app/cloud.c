#include "cloud.h"
#include "app_model.h"
#include "app_logic.h"
#include "app_config.h"
#include "command.h"
#include "esp8266.h"
#include "blynk_protocol.h"
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Một datastream gửi lên Blynk */
typedef struct {
    int pin;              /* chân ảo, -1 = không dùng */
    int32_t deadband;     /* chỉ gửi khi giá trị đổi ít nhất chừng này (cùng đơn vị với value) */
    uint32_t min_interval;
    bool tenths;          /* value là phần mười (253 -> "25.3") */
    bool sent;
    int32_t last;
    uint32_t last_ms;
} stream_t;

enum { S_TEMP, S_HUM, S_GAS, S_FALL, S_HR, S_SPO2, S_PITCH, S_ROLL, S_ALARM, S_STATUS, S_LED,
       S_SIMV, S_SMOKE, S_COUNT };

/* SpO2: datastream Integer thì gửi số nguyên làm tròn (đổi >= 1 %), Double thì 1 số lẻ (đổi >= 0.5 %) */
#define SPO2_TENTHS   (BLYNK_SPO2_DECIMALS != 0)
#define SPO2_DEADBAND (SPO2_TENTHS ? 5 : 1)

#define STREAM(p, band, interval, x10) { .pin = (p), .deadband = (band), .min_interval = (interval), .tenths = (x10) }
static stream_t streams[S_COUNT] = {
    [S_TEMP]   = STREAM(BLYNK_PIN_TEMP, 1, APP_CLOUD_MIN_INTERVAL_MS, true),   /* 0.1 °C */
    [S_HUM]    = STREAM(BLYNK_PIN_HUMIDITY, 10, APP_CLOUD_MIN_INTERVAL_MS, true),   /* 1 % */
    [S_GAS]    = STREAM(BLYNK_PIN_GAS, 2, APP_CLOUD_MIN_INTERVAL_MS, false),
    [S_FALL]   = STREAM(BLYNK_PIN_FALL, 1, 0U, false),                           /* gửi ngay */
    [S_HR]     = STREAM(BLYNK_PIN_HR, 2, APP_CLOUD_MIN_INTERVAL_MS, false),
    [S_SPO2]   = STREAM(BLYNK_PIN_SPO2, SPO2_DEADBAND, APP_CLOUD_MIN_INTERVAL_MS, SPO2_TENTHS),
    [S_PITCH]  = STREAM(BLYNK_PIN_PITCH, 50, APP_CLOUD_MIN_INTERVAL_MS, true),   /* 5 độ */
    [S_ROLL]   = STREAM(BLYNK_PIN_ROLL, 50, APP_CLOUD_MIN_INTERVAL_MS, true),
    [S_ALARM]  = STREAM(BLYNK_PIN_ALARM, 1, 0U, false),                          /* gửi ngay */
    [S_STATUS] = STREAM(BLYNK_PIN_STATUS, 1, 0U, false),
    [S_LED]    = STREAM(BLYNK_PIN_LED, 1, 0U, false),
    [S_SIMV]   = STREAM(BLYNK_PIN_SIM_VITALS, 1, 0U, false),   /* trạng thái công tắc giả lập */
    [S_SMOKE]  = STREAM(BLYNK_PIN_SMOKE, 1, 0U, false),        /* gửi ngay */
};

static uint32_t seen_session;
static uint8_t last_alarm;

/* Mặt nạ cảm biến lỗi: bit0 MPU, bit1 MAX, bit2 DHT, bit3 MQ */
static unsigned fault_mask(uint32_t now)
{
    unsigned m = 0U;
    if (!sensor_fresh(&g_app.motion, now, APP_STALE_MOTION_MS)) m |= 1U;
    if (APP_OPTICAL_REQUIRED && !sensor_fresh(&g_app.optical, now, APP_STALE_OPTICAL_MS)) m |= 2U;
    if (!sensor_fresh(&g_app.environment, now, APP_STALE_ENV_MS)) m |= 4U;
    if (!sensor_fresh(&g_app.gas, now, APP_STALE_GAS_MS)) m |= 8U;
    return m;
}

const char *cloud_status_text(char *out, unsigned cap)
{
    uint32_t now = HAL_GetTick();
    switch (g_app.alarm) {
    case ALARM_MOTION:
        snprintf(out, cap, "%s", g_app.fall ? "NGÃ! Cần hỗ trợ" :
                 g_app.collision ? "VA CHẠM MẠNH!" : "NGÃ / VA CHẠM (giả lập)");
        break;
    case ALARM_SMOKE:
        snprintf(out, cap, "KHÓI / KHÍ GAS!");
        break;
    case ALARM_FAULT: {
        unsigned m = fault_mask(now);
        snprintf(out, cap, "Lỗi cảm biến:%s%s%s%s%s", (m & 1U) ? " MPU" : "", (m & 2U) ? " MAX" : "",
                 (m & 4U) ? " DHT" : "", (m & 8U) ? " MQ" : "",
                 (m == 0U && !g_app.mq_calibrated) ? " MQ chưa có nền" : "");
        break;
    }
    default:
        snprintf(out, cap, "%s", g_app.mq_calibrated ? "Bình thường" : "Bình thường (MQ-2 đang sấy)");
        break;
    }
    return out;
}

/* Tạo một bản tin ghi chân ảo và thêm vào hàng đợi gửi. */
static bool send_value(stream_t *s, int32_t value, const char *text, uint32_t now)
{
    char buf[48];
    if (text == NULL) {
        if (s->tenths) format_x10(buf, sizeof(buf), true, (int)value);
        else snprintf(buf, sizeof(buf), "%ld", (long)value);
        text = buf;
    }
    uint8_t frame[96];
    size_t n = blynk_virtual_write(frame, sizeof(frame), esp8266_next_id(), s->pin, text);
    if (n == 0U || !esp8266_queue(frame, (unsigned)n)) return false;
    s->sent = true; s->last = value; s->last_ms = now;
    return true;
}

/* Gửi nếu: chưa gửi lần nào, hoặc đổi vượt ngưỡng (và đã qua khoảng tối thiểu),
 * hoặc đã quá lâu chưa gửi lại. valid = false: không gửi (giữ số cũ trên app). */
static void update(stream_t *s, bool valid, int32_t value, const char *text, uint32_t now)
{
    if (s->pin < 0 || !valid) return;
    uint32_t age = now - s->last_ms;
    bool changed = labs((long)(value - s->last)) >= (long)s->deadband;
    if (!s->sent || (changed && age >= s->min_interval) || age >= APP_CLOUD_REFRESH_MS)
        (void)send_value(s, value, text, now);
}

static void send_event(const char *code, const char *text)
{
    if (code[0] == '\0') return;          /* template chưa có event này: không gửi */
    uint8_t frame[112];
    size_t n = blynk_event(frame, sizeof(frame), esp8266_next_id(), code, text);
    if (n) (void)esp8266_queue(frame, (unsigned)n);
}

/* Lệnh từ app Blynk: công tắc / nút gửi "1" khi bấm, "0" khi thả. */
static void handle_writes(void)
{
    int pin; char value[24];
    while (esp8266_take_write(&pin, value, sizeof(value))) {
        bool on = value[0] != '\0' && strcmp(value, "0") != 0;
        if (pin == BLYNK_PIN_LED) (void)app_command(on ? "led_on" : "led_off");
        else if (pin == BLYNK_PIN_SIM_VITALS) (void)app_command(on ? "sim_vitals_on" : "sim_vitals_off");
        else if (!on) continue;                         /* nút nhả: bỏ qua */
        else if (pin == BLYNK_PIN_SIM_FALL) (void)app_command("sim_fall");
        else if (pin == BLYNK_PIN_SIM_SMOKE) (void)app_command("sim_smoke");
        else if (pin == BLYNK_PIN_CLEAR) (void)app_command("clear");
    }
}

void cloud_task(void)
{
    uint32_t now = HAL_GetTick();
    if (!esp8266_online()) return;
    if (esp8266_session() != seen_session) {    /* vừa kết nối (lại): gửi lại tất cả */
        seen_session = esp8266_session();
        for (unsigned i = 0; i < S_COUNT; i++) streams[i].sent = false;
        last_alarm = g_app.alarm;
    }
    handle_writes();

    /* Cảnh báo mới -> sự kiện để điện thoại hiện thông báo */
    if (g_app.alarm != last_alarm) {
        if (g_app.alarm == ALARM_MOTION) send_event(BLYNK_EVENT_FALL, "Mũ phát hiện ngã / va chạm mạnh");
        if (g_app.alarm == ALARM_SMOKE) send_event(BLYNK_EVENT_SMOKE, "Mũ phát hiện khói / khí gas");
        last_alarm = g_app.alarm;
    }

    bool env = sensor_fresh(&g_app.environment, now, APP_STALE_ENV_MS);
    bool mpu = sensor_fresh(&g_app.motion, now, APP_STALE_MOTION_MS);
    bool gas = sensor_fresh(&g_app.gas, now, APP_STALE_GAS_MS) && g_app.mq_calibrated;
    char status[64];
    cloud_status_text(status, sizeof(status));
    /* Khóa trạng thái: đổi khi mức cảnh báo, cảm biến lỗi hoặc trạng thái MQ đổi */
    int32_t status_key = (int32_t)(g_app.alarm * 64U + fault_mask(now) * 4U +
                                   (g_app.mq_calibrated ? 2U : 0U) + (g_app.fall ? 1U : 0U));

    update(&streams[S_ALARM], true, g_app.alarm, NULL, now);
    update(&streams[S_STATUS], true, status_key, status, now);
    update(&streams[S_LED], true, g_app.base_led ? 1 : 0, NULL, now);
    /* Gửi lại trạng thái công tắc: mũ khởi động lại luôn ở "tắt", nút trên app tự về khớp */
    update(&streams[S_SIMV], true, g_app.sim_vitals ? 1 : 0, NULL, now);
    update(&streams[S_TEMP], env, g_app.temp_x10, NULL, now);
    update(&streams[S_HUM], env, g_app.humidity_x10, NULL, now);
    update(&streams[S_GAS], gas, g_app.mq_index, NULL, now);
    update(&streams[S_HR], true, g_app.hr_valid ? g_app.hr : 0, NULL, now);
    update(&streams[S_FALL], true, g_app.alarm == ALARM_MOTION ? 1 : 0, NULL, now);
    update(&streams[S_SMOKE], true, g_app.smoke_alarm ? 1 : 0, NULL, now);
    int32_t spo2 = !g_app.spo2_valid ? 0 : SPO2_TENTHS ? g_app.spo2_x10 : (g_app.spo2_x10 + 5) / 10;
    update(&streams[S_SPO2], true, spo2, NULL, now);
    update(&streams[S_PITCH], mpu, g_app.pitch_x10, NULL, now);
    update(&streams[S_ROLL], mpu, g_app.roll_x10, NULL, now);
}
