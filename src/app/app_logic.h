#ifndef APP_LOGIC_H
#define APP_LOGIC_H
/* Logic không phụ thuộc phần cứng: ưu tiên cảnh báo, xu hướng MQ-2, chuỗi trạng thái,
 * ước lượng HR/SpO2. Được biên dịch cho cả vi điều khiển lẫn host test trên PC. */
#include "app_model.h"

typedef struct {
    bool motion_held, smoke_held;
    uint32_t motion_until, smoke_until;
} alarm_state_t;
void alarm_evaluate(alarm_state_t *state, app_model_t *model, uint32_t now);
const char *alarm_name(uint8_t alarm);

typedef struct {
    uint32_t sum;
    uint16_t baseline, count, filtered;
    uint8_t trigger_count, recover_count;
    bool filter_ready;
} gas_filter_t;
void gas_update(gas_filter_t *state, app_model_t *model, uint16_t raw, uint32_t now);

/* Một dòng tóm tắt mọi thông số, in ra UART khi gõ lệnh "status" (để debug). */
int status_format(char *out, size_t capacity, const app_model_t *model, uint32_t now);
/* In giá trị phần mười (vd 253 -> "25.3"), hoặc "--" khi valid = false. */
void format_x10(char *out, size_t capacity, bool valid, int value);

typedef struct {
    uint16_t ir[400], red[400];
    uint16_t head, count, stride;
    uint8_t bad_count;   /* số mẫu ngoài dải liên tiếp */
} ppg_state_t;
void ppg_reset(ppg_state_t *state, app_model_t *model);
void ppg_push(ppg_state_t *state, app_model_t *model, uint16_t ir, uint16_t red);

/* Chế độ giả lập nhịp tim / SpO2 (APP_SIM_VITALS = 1): ghi đè kết quả đo bằng giá trị của
 * người bình thường lấy từ một mảng cho trước, cộng nhiễu ngẫu nhiên nhỏ, đổi chậm và mượt. */
typedef struct {
    uint32_t rng, start_ms, next_ms;
    uint16_t hr, spo2_x10;
    uint8_t index, step;
    bool started;
} vitals_sim_t;
void vitals_sim_apply(vitals_sim_t *state, app_model_t *model, uint32_t now);
#endif
