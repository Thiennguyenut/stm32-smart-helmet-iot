#ifndef BLYNK_PROTOCOL_H
#define BLYNK_PROTOCOL_H
/*
 * Giao thức nhị phân của Blynk (dạng thư viện Blynk dùng khi kết nối TCP không mã hóa,
 * cổng 80). Mỗi bản tin gồm 5 byte đầu + phần thân:
 *     [lệnh 1 byte][mã bản tin 2 byte][độ dài thân 2 byte][thân...]
 * Riêng bản tin phản hồi (lệnh 0) không có thân: 2 byte cuối là mã trạng thái (200 = OK).
 * Các số 2 byte đều theo thứ tự byte lớn trước (big-endian).
 * Module này chỉ đóng gói / giải mã, không phụ thuộc phần cứng.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    BLYNK_CMD_RESPONSE = 0,
    BLYNK_CMD_PING = 6,
    BLYNK_CMD_INTERNAL = 17,     /* thông tin thiết bị gửi sau khi đăng nhập */
    BLYNK_CMD_HARDWARE = 20,     /* "vw" ghi chân ảo (hai chiều) */
    BLYNK_CMD_HW_LOGIN = 29,     /* đăng nhập bằng auth token */
    BLYNK_CMD_REDIRECT = 41,     /* server yêu cầu chuyển sang server khác */
    BLYNK_CMD_EVENT_LOG = 64,    /* sự kiện (hiện thông báo trên điện thoại) */
};
enum {
    BLYNK_STATUS_OK = 200,
    BLYNK_STATUS_INVALID_TOKEN = 9,
};

/* Đóng gói một bản tin. Trả về số byte đã ghi, 0 nếu bộ đệm không đủ chỗ. */
size_t blynk_frame(uint8_t *out, size_t cap, uint8_t cmd, uint16_t id,
                   const void *body, size_t body_len);
/* Bản tin ghi chân ảo: thân = "vw\0<pin>\0<value>" */
size_t blynk_virtual_write(uint8_t *out, size_t cap, uint16_t id, int pin, const char *value);
/* Bản tin sự kiện: thân = "<event_code>\0<mô tả>" */
size_t blynk_event(uint8_t *out, size_t cap, uint16_t id, const char *code, const char *text);
/* Phản hồi OK cho bản tin có mã id (dùng khi server gửi ping) */
size_t blynk_response(uint8_t *out, size_t cap, uint16_t id, uint16_t status);

/* Bộ giải mã luồng byte nhận từ server (đã bỏ phần "+IPD,n:" của ESP). */
typedef struct {
    uint8_t header[5];
    uint8_t body[96];
    uint16_t header_used, body_len, body_used;
    bool body_truncated;
    /* Kết quả của bản tin vừa nhận đủ (has_message = true): */
    bool has_message;
    uint8_t cmd;
    uint16_t id, status;          /* status chỉ có nghĩa khi cmd = BLYNK_CMD_RESPONSE */
} blynk_rx_t;

void blynk_rx_reset(blynk_rx_t *rx);
/* Nạp 1 byte. Trả về true khi vừa nhận đủ một bản tin (đọc các trường ở trên,
 * rồi xử lý trước khi nạp byte tiếp theo). */
bool blynk_rx_feed(blynk_rx_t *rx, uint8_t byte);
/* Tách "vw\0<pin>\0<value>" từ thân bản tin HARDWARE. Trả về false nếu không phải vw. */
bool blynk_parse_virtual_write(const blynk_rx_t *rx, int *pin, const char **value);
#endif
