#include "app_logic.h"
#include "app_config.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

const char *alarm_name(uint8_t alarm)
{
    switch (alarm) {
    case ALARM_MOTION: return "FALL/COLLISION";
    case ALARM_SMOKE: return "SMOKE";
    case ALARM_FAULT: return "SENSOR_FAULT";
    default: return "NORMAL";
    }
}

void alarm_evaluate(alarm_state_t *s, app_model_t *m, uint32_t now)
{
    /* Lệnh "clear" tắt các cảnh báo đang giữ; nếu nguy hiểm vẫn còn thì sẽ báo lại ngay. */
    if (m->clear_request) {
        s->motion_held = s->smoke_held = false;
        m->clear_request = false;
    }
    if (m->fall || m->collision || m->sim_motion_request) {
        s->motion_until = now + APP_MOTION_HOLD_MS;
        s->motion_held = true;
    }
    if (m->smoke || m->sim_smoke_request) {
        s->smoke_until = now + APP_SMOKE_HOLD_MS;
        s->smoke_held = true;
    }
    m->sim_motion_request = m->sim_smoke_request = false;
    if (s->motion_held && time_due(now, s->motion_until)) s->motion_held = false;
    if (s->smoke_held && time_due(now, s->smoke_until)) s->smoke_held = false;
    m->smoke_alarm = s->smoke_held;     /* cho Blynk V8: không bị cảnh báo ngã che mất */
    bool fault = !sensor_fresh(&m->motion, now, APP_STALE_MOTION_MS) ||
                 (APP_OPTICAL_REQUIRED && !sensor_fresh(&m->optical, now, APP_STALE_OPTICAL_MS)) ||
                 !sensor_fresh(&m->environment, now, APP_STALE_ENV_MS) ||
                 !sensor_fresh(&m->gas, now, APP_STALE_GAS_MS) ||
                 (!m->mq_calibrated && now >= (APP_MQ_WARMUP_MS + 15000U));
    m->alarm = s->motion_held ? ALARM_MOTION : s->smoke_held ? ALARM_SMOKE :
               fault ? ALARM_FAULT : ALARM_NONE;
    /* LED tự nháy 2 chân: chỉ bật/tắt nguồn, phần mềm không chọn được màu. */
    m->led_out = m->alarm == ALARM_MOTION || m->alarm == ALARM_SMOKE ||
                 (m->alarm == ALARM_NONE && m->base_led);
    m->led_in = m->alarm == ALARM_MOTION || m->alarm == ALARM_FAULT ||
                (m->alarm == ALARM_NONE && m->base_led);
}

void gas_update(gas_filter_t *s, app_model_t *m, uint16_t raw, uint32_t now)
{
    m->mq_raw = raw;
    m->mq_mv = (uint16_t)(((uint32_t)raw * 3300U + 2047U) / 4095U);
    /* Theo schematic R1=10k, R2=15k: Vadc = 0.6*Vao. Đây KHÔNG phải quy đổi ra ppm. */
    m->mq_ao_mv = (uint16_t)(((uint32_t)m->mq_mv * 5U) / 3U);
    m->gas.updated_ms = now;
    m->gas.valid = raw > 5U && raw < 4090U;
    if (!m->gas.valid) { m->gas.errors++; return; }
    s->filtered = !s->filter_ready ? raw : (uint16_t)((3U*s->filtered + raw + 2U)/4U);
    s->filter_ready = true;
    if (!m->mq_calibrated && now < APP_MQ_WARMUP_MS) return;
    if (!m->mq_calibrated) {
        s->sum += s->filtered;
        if (++s->count < APP_MQ_CAL_SAMPLES) return;
        s->baseline = (uint16_t)(s->sum / s->count);
        m->mq_calibrated = s->baseline > 5U;
    }
    if (!m->mq_calibrated) return;
    uint32_t idx = ((uint32_t)s->filtered * 100U) / s->baseline;
    m->mq_index = (idx > 0xFFFFU) ? 0xFFFFU : (uint16_t)idx;
    if (!m->smoke) {
        s->recover_count = 0U;
        s->trigger_count = m->mq_index >= APP_MQ_ON_INDEX ? s->trigger_count+1U : 0U;
        if (s->trigger_count >= 3U) { m->smoke = true; s->trigger_count = 0U; }
    } else {
        s->trigger_count = 0U;
        s->recover_count = m->mq_index <= APP_MQ_OFF_INDEX ? s->recover_count+1U : 0U;
        if (s->recover_count >= 10U) { m->smoke = false; s->recover_count = 0U; }
    }
}

/* In giá trị phần mười (vd 253 -> "25.3"), hoặc "--" khi dữ liệu không hợp lệ. */
void format_x10(char *out, size_t cap, bool valid, int value)
{
    if (!valid) { snprintf(out, cap, "--"); return; }
    unsigned a = (unsigned)(value < 0 ? -value : value);
    snprintf(out, cap, "%s%u.%u", value < 0 ? "-" : "", a / 10U, a % 10U);
}

int status_format(char *out, size_t cap, const app_model_t *m, uint32_t now)
{
    bool env = sensor_fresh(&m->environment, now, APP_STALE_ENV_MS);
    bool mpu = sensor_fresh(&m->motion, now, APP_STALE_MOTION_MS);
    bool gas = sensor_fresh(&m->gas, now, APP_STALE_GAS_MS);
    char t[12], h[12], p[12], r[12], spo2[12], hr[8], mq[16];
    format_x10(t, sizeof(t), env, m->temp_x10);
    format_x10(h, sizeof(h), env, (int)m->humidity_x10);
    format_x10(p, sizeof(p), mpu, m->pitch_x10);
    format_x10(r, sizeof(r), mpu, m->roll_x10);
    format_x10(spo2, sizeof(spo2), m->spo2_valid, (int)m->spo2_x10);
    if (m->hr_valid) snprintf(hr, sizeof(hr), "%u", m->hr); else snprintf(hr, sizeof(hr), "--");
    if (!gas) snprintf(mq, sizeof(mq), "--");
    else if (!m->mq_calibrated) snprintf(mq, sizeof(mq), "warmup");
    else snprintf(mq, sizeof(mq), "%u", m->mq_index);
    int n = snprintf(out, cap,
        "[%5lus] T=%sC H=%s%% | MQ=%s raw=%u | pitch=%s roll=%s | %s HR=%s SpO2=%s "
        "IR=%u RED=%u LED=%02X/%02X | ALARM=%u %s | LED out=%u in=%u | blynk=%u\r\n",
        (unsigned long)(now / 1000U), t, h, mq, m->mq_raw, p, r,
        m->max_part ? (m->finger ? "finger" : "no-finger") : "MAX=none",
        hr, spo2, m->ir_raw, m->red_raw, m->max_led_red, m->max_led_ir,
        m->alarm, alarm_name(m->alarm), m->led_out, m->led_in, m->network_ready);
    if (n < 0 || (size_t)n >= cap) { if (cap) out[0] = '\0'; return -1; }
    return n;
}

/* ---- Giả lập nhịp tim / SpO2 ---- */
/* Nhịp tim lúc nghỉ (bpm) và SpO2 (×10) của người bình thường; mỗi 3 s chuyển sang giá trị kế */
static const uint8_t SIM_HR[16] = { 72, 74, 75, 73, 71, 72, 76, 78, 77, 75, 73, 72, 70, 71, 73, 74 };
static const uint16_t SIM_SPO2_X10[8] = { 975, 980, 982, 978, 976, 981, 985, 979 };

static uint32_t sim_rand(vitals_sim_t *s)          /* xorshift32 */
{
    s->rng ^= s->rng << 13; s->rng ^= s->rng >> 17; s->rng ^= s->rng << 5;
    return s->rng;
}
static int sim_jitter(vitals_sim_t *s, int range)  /* số ngẫu nhiên trong [-range, range] */
{
    return (int)(sim_rand(s) % (uint32_t)(2 * range + 1)) - range;
}
/* Tiến về đích, mỗi lần tối đa max_step: số liệu đổi mượt, không nhảy đột ngột */
static uint16_t sim_toward(uint16_t value, int target, int max_step)
{
    int d = target - (int)value;
    if (d > max_step) d = max_step;
    if (d < -max_step) d = -max_step;
    return (uint16_t)((int)value + d);
}

void vitals_sim_apply(vitals_sim_t *s, app_model_t *m, uint32_t now)
{
    if (!s->started) {
        s->started = true;
        s->rng = (now ^ 0x9E3779B9U) | 1U;
        s->start_ms = s->next_ms = now;
        s->hr = SIM_HR[0];
        s->spo2_x10 = SIM_SPO2_X10[0];
    }
    m->finger = true;
    /* 8 s đầu: "đang đo", giống thời gian gom cửa sổ của phép đo thật */
    if ((uint32_t)(now - s->start_ms) < 8000U) {
        m->hr = m->spo2_x10 = 0U;
        m->hr_valid = m->spo2_valid = false;
        return;
    }
    if (time_due(now, s->next_ms)) {           /* cập nhật mỗi 1 s */
        s->next_ms = now + 1000U;
        if (++s->step >= 3U) { s->step = 0U; s->index = (uint8_t)((s->index + 1U) % 16U); }
        int hr_target = SIM_HR[s->index] + sim_jitter(s, 1);
        int spo2_target = (int)SIM_SPO2_X10[s->index % 8U] + sim_jitter(s, 3);
        if (spo2_target > 990) spo2_target = 990;
        s->hr = sim_toward(s->hr, hr_target, 1);
        s->spo2_x10 = sim_toward(s->spo2_x10, spo2_target, 3);
    }
    m->hr = s->hr; m->hr_valid = true;
    m->spo2_x10 = s->spo2_x10; m->spo2_valid = true;
}

void ppg_reset(ppg_state_t *s, app_model_t *m)
{
    memset(s, 0, sizeof(*s));
    m->hr = m->spo2_x10 = 0U;
    m->hr_valid = m->spo2_valid = m->finger = false;
}

void ppg_push(ppg_state_t *s, app_model_t *m, uint16_t ir, uint16_t red)
{
    m->ir_raw = ir; m->red_raw = red;
    m->optical_samples++;
    if (ir < APP_MAX_FINGER_MIN || red < APP_MAX_FINGER_MIN ||
        ir >= APP_MAX_SATURATION || red >= APP_MAX_SATURATION) {
        /* Một gai nhiễu thì chỉ bỏ qua mẫu đó; phải nhiều mẫu lỗi liên tiếp mới coi là
           không tiếp xúc. Nhờ vậy một lần nhiễu không làm mất cả cửa sổ 4 s. */
        if (++s->bad_count >= APP_MAX_BAD_SAMPLES) ppg_reset(s, m);
        return;
    }
    s->bad_count = 0U;
    m->finger = true;
    s->ir[s->head] = ir; s->red[s->head] = red;
    s->head = (uint16_t)((s->head + 1U) % 400U);
    if (s->count < 400U) s->count++;
    if (++s->stride < 100U || s->count < 400U) return;
    s->stride = 0U;
    float mi = 0, mr = 0;
    for (unsigned i=0; i<400U; i++) { mi += s->ir[i]; mr += s->red[i]; }
    mi /= 400.0f; mr /= 400.0f;
    float vi = 0, vr = 0, cross = 0;
    for (unsigned i=0; i<400U; i++) {
        float a = s->ir[i]-mi, b = s->red[i]-mr;
        vi += a*a; vr += b*b; cross += a*b;
    }
    m->hr_valid = m->spo2_valid = false;
    m->hr = m->spo2_x10 = 0U;
    if (vi < 400.0f*25.0f || vr < 400.0f*25.0f ||
        sqrtf(vi/400.0f)/mi < 0.0005f || cross/sqrtf(vi*vr) < 0.7f) return;
    /* Gộp trung bình mỗi 4 mẫu trước khi tính tương quan: còn 100 điểm ở 25 Hz.
       Giảm khối lượng tính số thực (Cortex-M3 không có FPU) để kịp đọc FIFO. */
    float ac[100];
    for (unsigned i=0;i<100U;i++) {
        float sum=0;
        for (unsigned k=0;k<4U;k++) sum+=s->ir[(s->head+4U*i+k)%400U];
        ac[i]=sum*0.25f-mi;
    }
    /* Lọc thông cao bằng trung bình trượt (cửa sổ 25 điểm ~1 s) để khử trôi đường nền */
    float hp[100];
    for (unsigned i = 0; i < 100U; i++) {
        unsigned lo = i >= 12U ? i - 12U : 0U;
        unsigned hi = i + 12U <= 99U ? i + 12U : 99U;
        float sum = 0.0f;
        for (unsigned k = lo; k <= hi; k++) sum += ac[k];
        hp[i] = ac[i] - sum / (float)(hi - lo + 1U);
    }
    float corr[32];
    for (unsigned lag = 7U; lag <= 38U; lag++) {
        float xy = 0, xx = 0, yy = 0;
        for (unsigned i = lag; i < 100U; i++) {
            float x = hp[i], y = hp[i - lag];
            xy += x * y; xx += x * x; yy += y * y;
        }
        corr[lag - 7U] = (xx * yy > 0.0f) ? (xy / sqrtf(xx * yy)) : 0.0f;
    }
    unsigned lag_best = 0U;
    float best_corr = 0.50f;
    for (unsigned lag = 8U; lag <= 37U; lag++) {
        float c = corr[lag - 7U];
        if (c >= best_corr && c > corr[lag - 8U] && c >= corr[lag - 6U]) {
            best_corr = c;
            lag_best = lag;
            break; /* Lấy đỉnh nhịp tim rõ ràng đầu tiên */
        }
    }
    if (lag_best == 0U) return;
    m->hr = (uint16_t)((1500U + lag_best/2U)/lag_best);
    m->hr_valid = true;
    if (sqrtf(vi/400.0f)/mi < APP_SPO2_MIN_PERFUSION) return;   /* nhịp yếu: có HR, chưa có SpO2 */
    float ratio = (sqrtf(vr)/mr)/(sqrtf(vi)/mi);
    float estimate = 110.0f - 25.0f*ratio;
    /* Ước lượng phục vụ học tập, chưa hiệu chuẩn. Kết quả xấu thì loại bỏ, không ép giá trị. */
    if (ratio >= 0.4f && ratio <= 1.4f && estimate >= 75.0f && estimate <= 100.0f) {
        m->spo2_x10 = (uint16_t)(estimate*10.0f + 0.5f);
        m->spo2_valid = true;
    }
}
