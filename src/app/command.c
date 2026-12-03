#include "command.h"
#include "app_model.h"
#include "mpu6050.h"
#include "platform.h"
#include "app_logic.h"
#include "cloud.h"
#include <string.h>

static const char HELP[] =
    "CMD: led_on | led_off | sim_fall | sim_smoke | sim_vitals_on | sim_vitals_off | clear | status | help\r\n";

bool app_command(const char *line)
{
    if (strcmp(line, "led_on") == 0) g_app.base_led = true;
    else if (strcmp(line, "led_off") == 0) g_app.base_led = false;
    /* Sự kiện giả lập: trình diễn đường cảnh báo một cách an toàn, không cần va đập mũ. */
    else if (strcmp(line, "sim_fall") == 0) g_app.sim_motion_request = true;
    else if (strcmp(line, "sim_smoke") == 0) g_app.sim_smoke_request = true;
    /* Nhịp tim / SpO2 giả lập (chỉ có tác dụng khi build với APP_SIM_VITALS = 1) */
    else if (strcmp(line, "sim_vitals_on") == 0) g_app.sim_vitals = true;
    else if (strcmp(line, "sim_vitals_off") == 0) g_app.sim_vitals = false;
    else if (strcmp(line, "clear") == 0) { mpu6050_clear_alarm(); g_app.clear_request = true; }
    else if (strcmp(line, "status") == 0) {
        /* In một lần toàn bộ thông số (thông số hằng ngày xem trên app Blynk) */
        char text[256], state[64];
        uint32_t now = HAL_GetTick();
        if (status_format(text, sizeof(text), &g_app, now) > 0) platform_log(text);
        platform_log(cloud_status_text(state, sizeof(state)));
        platform_log("\r\n");
        return true;
    }
    else if (strcmp(line, "help") == 0) { platform_log(HELP); return true; }
    else {
        if (line[0] != '\0') platform_log("CMD,unknown; type help\r\n");
        return false;
    }
    platform_log("CMD,OK\r\n");
    return true;
}
