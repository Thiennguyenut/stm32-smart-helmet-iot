#ifndef PLATFORM_H
#define PLATFORM_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct { unsigned unused; } I2C_HandleTypeDef;
typedef enum { GPIO_PIN_RESET=0,GPIO_PIN_SET=1 } GPIO_PinState;
#define GPIOA ((void *)1)
#define GPIO_PIN_8 256U
GPIO_PinState HAL_GPIO_ReadPin(void *,uint16_t);
void HAL_GPIO_WritePin(void *,uint16_t,GPIO_PinState);
uint32_t platform_cycles(void);
uint32_t platform_elapsed_us(uint32_t);
bool platform_adc(uint16_t *);
extern I2C_HandleTypeDef hi2c1,hi2c2;
uint32_t HAL_GetTick(void);
bool platform_i2c_init(unsigned bus);
bool platform_i2c_probe(I2C_HandleTypeDef *,uint8_t);
uint32_t platform_i2c_error(I2C_HandleTypeDef *);
bool platform_read(I2C_HandleTypeDef *,uint8_t,uint8_t,uint8_t *,uint16_t);
bool platform_write(I2C_HandleTypeDef *,uint8_t,uint8_t,uint8_t);
bool platform_send(unsigned,const char *,size_t);
int platform_receive(unsigned);
void platform_log(const char *);
void platform_esp_baud(uint32_t);
void platform_watchdog_init(void);
void platform_watchdog_kick(void);
uint32_t platform_uart_errors(unsigned);
uint32_t platform_uart_overflows(unsigned);
#endif
