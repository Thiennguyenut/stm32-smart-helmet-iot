#ifndef PLATFORM_H
#define PLATFORM_H
#include "stm32f1xx_hal.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
extern I2C_HandleTypeDef hi2c1, hi2c2;
void platform_init(void);
bool platform_i2c_init(unsigned bus);
bool platform_i2c_probe(I2C_HandleTypeDef *h, uint8_t addr);   /* thiết bị có trả lời ACK không */
/* Mã lỗi để chẩn đoán: HAL ErrorCode (bit 0 BERR, 1 ARLO, 2 không ACK, 3 OVR, 5 TIMEOUT)
   + 0x10000 nếu bus đang báo BUSY + 0x20000 nếu HAL handle không ở trạng thái READY. */
uint32_t platform_i2c_error(I2C_HandleTypeDef *h);
bool platform_read(I2C_HandleTypeDef *h, uint8_t addr, uint8_t reg, uint8_t *data, uint16_t n);
bool platform_write(I2C_HandleTypeDef *h, uint8_t addr, uint8_t reg, uint8_t value);
bool platform_adc(uint16_t *raw);
void platform_leds(bool outside, bool inside);
void platform_status_led(bool on);            /* LED xanh PC13 trên Blue Pill */
uint32_t platform_cycles(void);
uint32_t platform_elapsed_us(uint32_t start);
void platform_delay_us(uint32_t us);
void platform_esp_baud(uint32_t baud);
bool platform_send(unsigned port, const char *bytes, size_t count);
int platform_receive(unsigned port);
void platform_log(const char *text);
void platform_watchdog_init(void);
void platform_watchdog_kick(void);
uint32_t platform_uart_errors(unsigned port);
uint32_t platform_uart_overflows(unsigned port);
#endif
