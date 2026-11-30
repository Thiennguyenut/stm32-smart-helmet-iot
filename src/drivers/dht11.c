#include "dht11.h"
#include "platform.h"
#include "app_model.h"
#include <string.h>

/* DHT11 ở chân PA8 (open-drain, rảnh ở mức HIGH). Xung khởi động không chặn: 20 ms
 * mức LOW được trải qua nhiều lần gọi; chỉ khung dữ liệu ~5 ms được đọc trong một lần gọi. */
static bool wait_level(GPIO_PinState state,uint32_t timeout)
{
    uint32_t start=platform_cycles();
    while (HAL_GPIO_ReadPin(GPIOA,GPIO_PIN_8)!=state)
        if (platform_elapsed_us(start)>=timeout) return false;
    return true;
}

static bool dht_frame(uint8_t bytes[5])
{
    memset(bytes,0,5U);
    HAL_GPIO_WritePin(GPIOA,GPIO_PIN_8,GPIO_PIN_SET);
    /* Ngắt vẫn bật; bộ đệm vòng UART vẫn nhận dữ liệu trong khung <= 5 ms này. */
    if (!wait_level(GPIO_PIN_SET,25U) || !wait_level(GPIO_PIN_RESET,120U) ||
        !wait_level(GPIO_PIN_SET,120U) || !wait_level(GPIO_PIN_RESET,120U)) return false;
    uint32_t frame_start=platform_cycles();
    for (unsigned bit=0;bit<40U;bit++) {
        if (platform_elapsed_us(frame_start)>5000U || !wait_level(GPIO_PIN_SET,100U)) return false;
        uint32_t high=platform_cycles();
        if (!wait_level(GPIO_PIN_RESET,120U)) return false;
        uint32_t us=platform_elapsed_us(high);
        if (us<10U || us>100U) return false;
        bytes[bit/8U]=(uint8_t)((bytes[bit/8U]<<1)|(us>50U ? 1U:0U));
    }
    return (uint8_t)(bytes[0]+bytes[1]+bytes[2]+bytes[3])==bytes[4] &&
           bytes[1]<=9U && bytes[2]<=60U && (bytes[3]&0x7FU)<=9U && bytes[0]<=100U;
}

void dht11_task(void)
{
    static uint32_t deadline=2200U;
    static bool start_low;
    uint32_t now=HAL_GetTick();
    if (!time_due(now,deadline)) return;
    if (!start_low) {
        if (HAL_GPIO_ReadPin(GPIOA,GPIO_PIN_8)==GPIO_PIN_RESET) {
            g_app.environment.valid=false; g_app.environment.errors++; deadline=now+2200U; return;
        }
        HAL_GPIO_WritePin(GPIOA,GPIO_PIN_8,GPIO_PIN_RESET);
        start_low=true; deadline=now+20U;
        return;
    }
    uint8_t bytes[5];
    bool ok=dht_frame(bytes);
    g_app.environment.valid=ok;
    if (ok) {
        uint16_t h=(uint16_t)(bytes[0]*10U+bytes[1]);
        if (h<=1000U) {
            int16_t t=(int16_t)(bytes[2]*10U+(bytes[3]&0x7FU));
            if (bytes[3]&0x80U) t=(int16_t)-t;
            g_app.temp_x10=t;
            g_app.humidity_x10=h;
            g_app.environment.updated_ms=HAL_GetTick();
        } else {
            g_app.environment.valid=false;
            g_app.environment.errors++;
        }
    } else g_app.environment.errors++;
    start_low=false; deadline=HAL_GetTick()+2200U;
}
