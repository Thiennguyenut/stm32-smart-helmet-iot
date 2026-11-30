#ifndef MPU6050_H
#define MPU6050_H
/* Driver MPU6050 (I2C1: PB6/PB7): góc nghiêng (Mahony), phát hiện ngã và va chạm. */

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Địa chỉ I2C của MPU6050 (chân AD0 nối GND) */
#define MPU6050_ADDR            0x68

/* Thanh ghi đầu của vùng dữ liệu đo */
#define MPU6050_ACCEL_XOUTH_REG 0x3B   /* gia tốc X byte cao (0x3B..0x40 là 3 trục gia tốc) */
#define MPU6050_GYRO_XOUTH_REG  0x43   /* con quay X byte cao (0x43..0x48 là 3 trục gyro) */

/* Khởi tạo: xóa trạng thái; việc cấu hình thanh ghi làm dần trong mpu6050_task() */
void mpu6050_init(void);

/* Tác vụ định kỳ của bộ lập lịch (gọi mỗi 10 ms) */
void mpu6050_task(void);

/* Đọc riêng dữ liệu thô (trả 0 = thành công, 1 = lỗi I2C) */
uint8_t mpu6050_get_gyroscope(short *gx, short *gy, short *gz);
uint8_t mpu6050_get_accelerometer(short *ax, short *ay, short *az);

/* Góc tư thế (độ) */
extern float pitch, roll, yaw;

/* Giá trị thô của cảm biến */
extern short aacx, aacy, aacz;
extern short gyrox, gyroy, gyroz;

/* Độ lớn vector: AVM = gia tốc, GVM = vận tốc góc (đơn vị thô) */
extern uint16_t AVM;
extern uint16_t GVM;

/* Cờ cảnh báo */
extern bool fall_flag;
extern bool collision_flag;

uint8_t mpu6050_is_ready(void);             // 1 = đã cấu hình và đã hiệu chuẩn gyro
uint8_t mpu6050_is_fall_alarm(void);        // 1 = đang báo ngã
uint8_t mpu6050_is_collision_alarm(void);   // 1 = đang báo va chạm mạnh
uint8_t mpu6050_get_alarm_flags(void);      // bit0 = ngã, bit1 = va chạm
void mpu6050_clear_alarm(void);             // xóa các cảnh báo đang được giữ

#ifdef __cplusplus
}
#endif

#endif /* MPU6050_H */
