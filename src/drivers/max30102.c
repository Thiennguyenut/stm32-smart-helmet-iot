#include "max30102.h"
#include "platform.h"
#include "app_model.h"
#include "app_logic.h"
#include "app_config.h"

/* Bản đồ thanh ghi MAX30102 (datasheet rev 1) */
#define MAX30102_ADDR     0x57U
#define REG_INTR_STATUS_1 0x00U
#define REG_INTR_STATUS_2 0x01U
#define REG_INTR_ENABLE_1 0x02U
#define REG_INTR_ENABLE_2 0x03U
#define REG_FIFO_WR_PTR   0x04U   /* tiếp theo là OVF_COUNTER (0x05) và FIFO_RD_PTR (0x06) */
#define REG_OVF_COUNTER   0x05U
#define REG_FIFO_RD_PTR   0x06U
#define REG_FIFO_DATA     0x07U
#define REG_FIFO_CONFIG   0x08U
#define REG_MODE_CONFIG   0x09U
#define REG_SPO2_CONFIG   0x0AU
#define REG_LED1_PA       0x0CU   /* LED đỏ */
#define REG_LED2_PA       0x0DU   /* LED hồng ngoại */
#define REG_PART_ID       0xFFU

#define PART_ID_MAX30102  0x15U
#define MODE_RESET        0x40U
#define MODE_SPO2         0x03U   /* đỏ + hồng ngoại */
#define FIFO_PTR_MASK     0x1FU   /* FIFO 32 mẫu */
#define BYTES_PER_SAMPLE  6U      /* RED[17:0] + IR[17:0], mỗi kênh 3 byte */
#define READ_MAX_SAMPLES  16U

#define AGC_SAMPLES       25U     /* đánh giá mức tín hiệu mỗi 25 mẫu = 0.25 s */

static uint8_t phase;
static uint32_t deadline = 500U;   /* như code test: chờ 500 ms sau khi bật nguồn rồi mới gọi I2C */
static uint32_t reset_deadline, last_sample;
static ppg_state_t ppg;
/* Tự chỉnh dòng LED (AGC): dòng cố định dễ làm tín hiệu bão hòa khi áp sát da (nhịp tim = 0)
   hoặc quá yếu. Cộng dồn mức tín hiệu, mỗi 0.25 s chỉnh dòng từng LED một bước. */
static uint8_t led_red = APP_MAX30102_LED_PA, led_ir = APP_MAX30102_LED_PA;
static uint32_t agc_sum_red, agc_sum_ir;
static uint8_t agc_count;

static bool wr(uint8_t reg, uint8_t val) { return platform_write(&hi2c2, MAX30102_ADDR, reg, val); }
static bool rd(uint8_t reg, uint8_t *v, uint16_t n) { return platform_read(&hi2c2, MAX30102_ADDR, reg, v, n); }
static bool wr_check(uint8_t reg, uint8_t val)
{
    uint8_t back = 0U;
    return wr(reg, val) && rd(reg, &back, 1U) && back == val;
}

/* Ghi lại lần hỏng gần nhất để chẩn đoán qua ST-Link (tools/max_status.ps1). */
static void diag(uint8_t step, uint8_t value)
{
    g_app.max_diag_step = step;
    g_app.max_diag_value = value;
    g_app.max_diag_i2c_err = platform_i2c_error(&hi2c2);
}

static void fail(uint32_t now)
{
    g_app.optical.valid = false;
    g_app.optical.errors++;
    ppg_reset(&ppg, &g_app);
    phase = 0U;
    deadline = now + 2000U;   /* chờ rồi thử lại; phần còn lại của hệ thống vẫn chạy */
}

/* Cấu hình theo đúng trình tự code test đã chạy được trên PCB. */
static bool configure(void)
{
    uint8_t mode = 0U, tmp = 0U;
    (void)rd(REG_INTR_STATUS_1, &tmp, 1U);           /* xóa cờ ngắt đang chờ (PWR_RDY...) */
    (void)rd(REG_INTR_STATUS_2, &tmp, 1U);
    return wr(REG_INTR_ENABLE_1, 0x00U) && wr(REG_INTR_ENABLE_2, 0x00U) &&   /* đọc kiểu hỏi vòng: tắt ngắt */
           wr(REG_FIFO_WR_PTR, 0U) && wr(REG_OVF_COUNTER, 0U) && wr(REG_FIFO_RD_PTR, 0U) &&
           wr_check(REG_FIFO_CONFIG, 0x1FU) &&       /* không lấy trung bình, cho ghi vòng, A_FULL = 15 */
           wr_check(REG_SPO2_CONFIG, 0x27U) &&       /* dải 4096 nA, 100 mẫu/s, xung 411 us (18 bit) */
           wr_check(REG_LED1_PA, led_red) &&
           wr_check(REG_LED2_PA, led_ir) &&
           wr(REG_MODE_CONFIG, MODE_SPO2) && rd(REG_MODE_CONFIG, &mode, 1U) &&
           (mode & 0x07U) == MODE_SPO2;
}

/* Một bước AGC cho một LED: gần bão hòa thì giảm 1/4, có tiếp xúc nhưng tín hiệu yếu thì
   tăng 1/3. Không có gì che cảm biến (tín hiệu rất thấp) thì giữ nguyên, tránh tăng dòng vô ích. */
static uint8_t agc_step(uint8_t pa, uint32_t level)
{
    uint32_t next = pa;
    if (level >= APP_MAX_AGC_HIGH) next = (uint32_t)pa * 3U / 4U;
    else if (level >= APP_MAX_FINGER_MIN && level < APP_MAX_AGC_LOW) next = (uint32_t)pa * 4U / 3U + 1U;
    if (next < APP_MAX_LED_MIN) next = APP_MAX_LED_MIN;
    if (next > APP_MAX_LED_MAX) next = APP_MAX_LED_MAX;
    return (uint8_t)next;
}

/* Gọi cho mỗi mẫu; trả về false nếu ghi thanh ghi LED bị lỗi I2C. */
static bool agc_update(uint16_t ir, uint16_t red)
{
    agc_sum_ir += ir; agc_sum_red += red;
    if (++agc_count < AGC_SAMPLES) return true;
    uint8_t new_red = agc_step(led_red, agc_sum_red / AGC_SAMPLES);
    uint8_t new_ir = agc_step(led_ir, agc_sum_ir / AGC_SAMPLES);
    agc_sum_ir = agc_sum_red = 0U; agc_count = 0U;
    if (new_red == led_red && new_ir == led_ir) return true;
    led_red = new_red; led_ir = new_ir;
    g_app.max_led_red = led_red; g_app.max_led_ir = led_ir;
    ppg_reset(&ppg, &g_app);              /* mức tín hiệu nhảy bậc: tính lại cửa sổ 4 s */
    return wr(REG_LED1_PA, led_red) && wr(REG_LED2_PA, led_ir);
}

void max30102_task(void)
{
    uint32_t now = HAL_GetTick();
    if (!time_due(now, deadline)) return;
    uint8_t value = 0U;

    if (phase == 0U) {   /* kiểm tra mã chip và bắt đầu reset mềm */
        g_app.max_part = 0U;
        uint8_t step = !platform_i2c_init(2U) ? 1U :
                       !platform_i2c_probe(&hi2c2, MAX30102_ADDR) ? 2U :
                       !rd(REG_PART_ID, &value, 1U) ? 3U :
                       value != PART_ID_MAX30102 ? 4U :
                       !wr(REG_MODE_CONFIG, MODE_RESET) ? 5U : 0U;
        if (step) {
            diag(step, value);
            fail(now);
            return;
        }
        phase = 1U;
        reset_deadline = now + 150U;
        deadline = now + 10U;
        return;
    }

    if (phase == 1U) {   /* chờ bit RESET tự xóa rồi cấu hình */
        if (!rd(REG_MODE_CONFIG, &value, 1U)) { diag(5U, 0U); fail(now); return; }
        if (value & MODE_RESET) {
            if (time_due(now, reset_deadline)) { diag(6U, value); fail(now); }
            return;
        }
        if (!configure()) { diag(7U, 0U); fail(now); return; }
        ppg_reset(&ppg, &g_app);
        agc_sum_ir = agc_sum_red = 0U; agc_count = 0U;
        phase = 2U;
        last_sample = now;
        g_app.max_part = PART_ID_MAX30102;
        g_app.max_led_red = led_red; g_app.max_led_ir = led_ir;
        platform_log("MAX30102,ID=0x15,configured,100sps,18bit\r\n");
        return;
    }

    /* bước 2: đọc hết FIFO. Đọc WR_PTR, OVF_COUNTER, RD_PTR trong một giao dịch I2C. */
    uint8_t pointers[3];
    if (!rd(REG_FIFO_WR_PTR, pointers, 3U)) { fail(now); return; }
    if ((pointers[1] & FIFO_PTR_MASK) != 0U) {   /* đã mất mẫu (tràn FIFO) */
        g_app.fifo_overflows++;
        fail(now);
        return;
    }
    uint8_t n = (uint8_t)((pointers[0] - pointers[2]) & FIFO_PTR_MASK);
    if (n == 0U) {
        /* FIFO rỗng (FIFO đầy mà chưa mất mẫu thì mẫu kế tiếp sẽ làm tràn và bị bắt
         * ở trên). Quá 1.5 s không có mẫu mới nghĩa là cảm biến đã ngừng. */
        if ((uint32_t)(now - last_sample) > 1500U) fail(now);
        return;
    }
    if (n > READ_MAX_SAMPLES) n = READ_MAX_SAMPLES;
    uint8_t raw[READ_MAX_SAMPLES * BYTES_PER_SAMPLE];
    if (!rd(REG_FIFO_DATA, raw, (uint16_t)(BYTES_PER_SAMPLE * n))) { fail(now); return; }
    for (unsigned i = 0; i < n; i++) {
        const uint8_t *s = &raw[BYTES_PER_SAMPLE * i];
        uint32_t red18 = ((uint32_t)(s[0] & 0x03U) << 16) | ((uint32_t)s[1] << 8) | s[2];
        uint32_t ir18 = ((uint32_t)(s[3] & 0x03U) << 16) | ((uint32_t)s[4] << 8) | s[5];
        uint16_t ir = (uint16_t)(ir18 >> 2), red = (uint16_t)(red18 >> 2);   /* giữ 16 bit cao */
        ppg_push(&ppg, &g_app, ir, red);
        if (!agc_update(ir, red)) { fail(now); return; }
    }
    last_sample = HAL_GetTick();
    g_app.optical.valid = true;
    g_app.optical.updated_ms = last_sample;
}
