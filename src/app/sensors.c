/* Lớp nối giữa các driver và bản ghi dùng chung g_app. */
#include "sensors.h"
#include "platform.h"
#include "app_model.h"
#include "app_logic.h"
#include "mpu6050.h"

static gas_filter_t gas_filter;

void sensors_init(void) { mpu6050_init(); }

void motion_task(void)
{
    bool was_ready=g_app.motion.valid;
    mpu6050_task();
    g_app.motion.valid=mpu6050_is_ready()!=0U;
    if (g_app.motion.valid) {
        g_app.motion.updated_ms=HAL_GetTick();
        g_app.pitch_x10=(int16_t)(pitch*10.0f);
        g_app.roll_x10=(int16_t)(roll*10.0f);
        g_app.yaw_x10=(int16_t)(yaw*10.0f);
        g_app.accel_norm=AVM; g_app.gyro_norm=GVM;
    } else if (was_ready) g_app.motion.errors++;
    g_app.fall=mpu6050_is_fall_alarm()!=0U;
    g_app.collision=mpu6050_is_collision_alarm()!=0U;
}

void mq2_task(void)
{
    uint16_t raw=0;
    if (platform_adc(&raw)) gas_update(&gas_filter,&g_app,raw,HAL_GetTick());
    else { g_app.gas.valid=false; g_app.gas.errors++; }
}
