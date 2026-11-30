#include "blynk_protocol.h"
#include <stdio.h>
#include <string.h>

size_t blynk_frame(uint8_t *out, size_t cap, uint8_t cmd, uint16_t id,
                   const void *body, size_t body_len)
{
    if (body_len > 0xFFFFU || cap < 5U + body_len) return 0U;
    out[0] = cmd;
    out[1] = (uint8_t)(id >> 8);
    out[2] = (uint8_t)id;
    out[3] = (uint8_t)(body_len >> 8);
    out[4] = (uint8_t)body_len;
    if (body_len) memcpy(&out[5], body, body_len);
    return 5U + body_len;
}

size_t blynk_virtual_write(uint8_t *out, size_t cap, uint16_t id, int pin, const char *value)
{
    char body[80];
    int n = snprintf(body, sizeof(body), "vw%c%d%c%s", 0, pin, 0, value);
    if (n < 0 || (size_t)n >= sizeof(body)) return 0U;
    return blynk_frame(out, cap, BLYNK_CMD_HARDWARE, id, body, (size_t)n);
}

size_t blynk_event(uint8_t *out, size_t cap, uint16_t id, const char *code, const char *text)
{
    char body[96];
    int n = snprintf(body, sizeof(body), "%s%c%s", code, 0, text);
    if (n < 0 || (size_t)n >= sizeof(body)) return 0U;
    return blynk_frame(out, cap, BLYNK_CMD_EVENT_LOG, id, body, (size_t)n);
}

size_t blynk_response(uint8_t *out, size_t cap, uint16_t id, uint16_t status)
{
    if (cap < 5U) return 0U;
    out[0] = BLYNK_CMD_RESPONSE;
    out[1] = (uint8_t)(id >> 8);
    out[2] = (uint8_t)id;
    out[3] = (uint8_t)(status >> 8);
    out[4] = (uint8_t)status;
    return 5U;
}

void blynk_rx_reset(blynk_rx_t *rx) { memset(rx, 0, sizeof(*rx)); }

bool blynk_rx_feed(blynk_rx_t *rx, uint8_t byte)
{
    if (rx->has_message) {               /* bản tin trước đã được đọc: bắt đầu bản tin mới */
        rx->has_message = false;
        rx->header_used = rx->body_used = rx->body_len = 0U;
        rx->body_truncated = false;
    }
    if (rx->header_used < 5U) {
        rx->header[rx->header_used++] = byte;
        if (rx->header_used < 5U) return false;
        rx->cmd = rx->header[0];
        rx->id = (uint16_t)((rx->header[1] << 8) | rx->header[2]);
        uint16_t field = (uint16_t)((rx->header[3] << 8) | rx->header[4]);
        if (rx->cmd == BLYNK_CMD_RESPONSE) {     /* phản hồi: trường cuối là mã trạng thái */
            rx->status = field;
            rx->body_len = 0U;
            rx->has_message = true;
            return true;
        }
        rx->status = 0U;
        rx->body_len = field;
        if (field == 0U) { rx->has_message = true; return true; }
        return false;
    }
    /* Phần thân: giữ tối đa sizeof(body)-1 byte (chừa chỗ cho '\0'), phần thừa bỏ qua */
    if (rx->body_used < sizeof(rx->body) - 1U) rx->body[rx->body_used] = byte;
    else rx->body_truncated = true;
    rx->body_used++;
    if (rx->body_used < rx->body_len) return false;
    uint16_t kept = rx->body_used < sizeof(rx->body) - 1U ? rx->body_used
                                                         : (uint16_t)(sizeof(rx->body) - 1U);
    rx->body[kept] = 0U;
    rx->body_used = kept;
    rx->has_message = true;
    return true;
}

bool blynk_parse_virtual_write(const blynk_rx_t *rx, int *pin, const char **value)
{
    if (rx->cmd != BLYNK_CMD_HARDWARE || rx->body_truncated || rx->body_used < 5U) return false;
    const char *b = (const char *)rx->body;
    if (b[0] != 'v' || b[1] != 'w' || b[2] != '\0') return false;
    const char *p = b + 3;
    size_t pin_len = 0U;                 /* strnlen không có trong C11 chuẩn */
    while (3U + pin_len < rx->body_used && p[pin_len] != '\0') pin_len++;
    if (pin_len == 0U || pin_len > 3U || 3U + pin_len >= rx->body_used) return false;
    int n = 0;
    for (size_t i = 0; i < pin_len; i++) {
        if (p[i] < '0' || p[i] > '9') return false;
        n = n * 10 + (p[i] - '0');
    }
    *pin = n;
    *value = p + pin_len + 1U;          /* đã có '\0' ở cuối thân */
    return true;
}
