#ifndef ESP_PROTOCOL_H
#define ESP_PROTOCOL_H
/* Bộ phân tích phản hồi của ESP-AT ("OK", "ERROR", "SEND OK", "+IPD,n:<dữ liệu>"...).
 * Dữ liệu TCP trong "+IPD" là bản tin nhị phân của Blynk, được chuyển cho blynk_rx. */
#include <stdbool.h>
#include <stdint.h>
#include "blynk_protocol.h"

enum { ESP_OK=1U, ESP_ERROR=2U, ESP_PROMPT=4U, ESP_SENT=8U,
       ESP_CLOSED=16U, ESP_DISCONNECTED=32U, ESP_READY=64U, ESP_OVERFLOW=128U,
       ESP_BUSY=256U,      /* "busy p..." / "busy s...": ESP đang xử lý lệnh trước, gửi lại sau */
       ESP_ANY=512U };     /* nhận được ít nhất một dòng hợp lệ (baud đang đúng) */
typedef struct {
    char line[192];
    uint16_t used, events;
    uint32_t payload_remaining;   /* số byte dữ liệu TCP còn lại của "+IPD" hiện tại */
    bool discard;
    blynk_rx_t rx;                /* bản tin Blynk đang nhận */
} esp_parser_t;
void esp_parser_reset(esp_parser_t *parser);
/* Nạp 1 byte từ ESP. Trả về true khi vừa nhận đủ một bản tin Blynk (đọc parser->rx). */
bool esp_parser_feed(esp_parser_t *parser, uint8_t byte);
bool esp_at_quote(char *out, unsigned capacity, const char *in);
#endif
