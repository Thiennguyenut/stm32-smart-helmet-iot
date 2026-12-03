/*
 * Firmware Mũ bảo hiểm thông minh - STM32F103C8T6 (Blue Pill), schematic V0.12.
 *
 * Bộ lập lịch hợp tác: mỗi tác vụ ngắn và không chặn; main() gọi từng tác vụ khi
 * đến chu kỳ của nó. Dữ liệu đi qua bản ghi dùng chung g_app:
 *
 *   driver (MPU6050, MAX30102, DHT11, MQ-2)  ->  g_app  ->  alarm_task -> LED PB12/PB13
 *                                                    \->  cloud_task -> ESP-01 -> app Blynk IoT
 *   lệnh từ cổng UART1 / nút trên app Blynk -> app_command()
 */
#include "app_model.h"
#include "app_logic.h"
#include "app_config.h"
#include "command.h"
#include "platform.h"
#include "sensors.h"
#include "max30102.h"
#include "dht11.h"
#include "esp8266.h"
#include "cloud.h"
#include <string.h>

app_model_t g_app;
static alarm_state_t alarm_state;
static vitals_sim_t vitals_sim;

/* Đọc MAX30102. Khi công tắc giả lập V7 đang bật (chỉ có nếu build với APP_SIM_VITALS), ghi đè
   nhịp tim / SpO2 ngay sau đó, nên g_app luôn chứa giá trị giả lập khi cloud_task đọc. */
static void optical_task(void)
{
    static bool sim_was_on;
    max30102_task();
    bool sim_on = APP_SIM_VITALS && g_app.sim_vitals;
    if (sim_on) {
        vitals_sim_apply(&vitals_sim, &g_app, HAL_GetTick());
    } else if (sim_was_on) {
        /* Vừa tắt: bỏ số giả lập, quay về đo thật; lần bật sau lại "đo" 8 s từ đầu */
        memset(&vitals_sim, 0, sizeof(vitals_sim));
        g_app.hr = g_app.spo2_x10 = 0U;
        g_app.hr_valid = g_app.spo2_valid = false;
    }
    sim_was_on = sim_on;
}

static void alarm_task(void)
{
    uint32_t now = HAL_GetTick();
    alarm_evaluate(&alarm_state, &g_app, now);
    platform_leds(g_app.led_out, g_app.led_in);   /* LED ngoài / trong PB12, PB13 (nếu có gắn) */
    /* LED xanh PC13 trên Blue Pill thay cho LED ngoài: ngã / va chạm nháy nhanh (5 lần/s),
       khói nháy chậm (1 lần/s), lỗi cảm biến sáng liên tục, bình thường tắt. */
    bool board_led = g_app.alarm == ALARM_MOTION ? (now / 100U) % 2U == 0U :
                     g_app.alarm == ALARM_SMOKE  ? (now / 500U) % 2U == 0U :
                     g_app.alarm == ALARM_FAULT;
    platform_status_led(board_led);
}

/* Cổng lệnh UART1: mỗi dòng một lệnh (Hercules: tích "+CR/LF" khi gửi). */
static void console_task(void)
{
    static char line[32];
    static unsigned used;
    static bool discard;
    for (unsigned n = 0; n < 64U; n++) {
        int c = platform_receive(0U);
        if (c < 0) break;
        if (c == '\r' || c == '\n') {
            line[used] = '\0';
            if (!discard && used > 0U) (void)app_command(line);
            used = 0U; discard = false;
            continue;
        }
        if (c < 32 || c > 126 || used + 1U >= sizeof(line)) discard = true;
        if (!discard) line[used++] = (char)c;
    }
}

typedef struct {
    void (*run)(void);
    uint32_t period_ms, last_ms;
    uint32_t worst_us, late_runs;   /* số đo thời gian chạy, xem bằng debugger */
} scheduled_task_t;

scheduled_task_t g_tasks[] = {
    { esp8266_task,   1U,   0U, 0U, 0U },
    { optical_task,   10U,  0U, 0U, 0U },
    { motion_task,    10U,  0U, 0U, 0U },
    { alarm_task,     20U,  0U, 0U, 0U },
    { dht11_task,     1U,   0U, 0U, 0U },
    { mq2_task,       100U, 0U, 0U, 0U },
    { console_task,   10U,  0U, 0U, 0U },
    { cloud_task,     APP_CLOUD_PERIOD_MS, 0U, 0U, 0U },
};

int main(void)
{
    platform_init();
    platform_log("\r\n=== SMART HELMET V0.12 (STM32F103C8T6) ===\r\n");
    platform_log("MPU6050=I2C1 PB6/PB7 | MAX30102=I2C2 PB10/PB11 | DHT11=PA8 | MQ-2=PA0\r\n");
    platform_log("ESP-01=USART2 PA2/PA3 | LED out=PB12 in=PB13 | debug=USART1 115200\r\n");
    platform_log(APP_DEMO_MODE ? "DEMO MODE: MQ-2 warm-up 20 s\r\n" : "MQ-2 warm-up 180 s\r\n");
    if (APP_SIM_VITALS) platform_log("SIM VITALS available: Blynk V7 switch / sim_vitals_on = simulated HR/SpO2\r\n");
    platform_log("Keep the helmet still for ~2 s (gyro calibration). Data: Blynk app. Type 'help'.\r\n");
    sensors_init();
    platform_watchdog_init();
    for (;;) {
        platform_watchdog_kick();
        for (unsigned i = 0; i < sizeof(g_tasks) / sizeof(g_tasks[0]); i++) {
            scheduled_task_t *t = &g_tasks[i];
            uint32_t now = HAL_GetTick(), elapsed = now - t->last_ms;
            if (elapsed < t->period_ms) continue;
            if (elapsed >= t->period_ms * 2U) t->late_runs++;
            t->last_ms += t->period_ms;
            if ((uint32_t)(now - t->last_ms) >= t->period_ms) t->last_ms = now;  /* trễ quá thì bắt kịp, không chạy bù dồn dập */
            uint32_t start = platform_cycles();
            t->run();
            uint32_t us = platform_elapsed_us(start);
            if (us > t->worst_us) t->worst_us = us;
        }
    }
}
