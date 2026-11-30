#ifndef ESP8266_H
#define ESP8266_H
/*
 * ESP-01 (firmware ESP-AT) trên USART2 PA2/PA3, kết nối Blynk IoT.
 * Trình tự: AT -> vào Wi-Fi -> mở TCP tới server Blynk (cổng 80) -> đăng nhập bằng
 * auth token -> gửi/nhận bản tin Blynk. Mất kết nối thì tự kết nối lại; mũ vẫn
 * cảnh báo tại chỗ bình thường khi không có mạng.
 */
#include <stdbool.h>
#include <stdint.h>

void esp8266_task(void);            /* gọi mỗi 1 ms */
bool esp8266_online(void);          /* đã đăng nhập Blynk thành công */
uint32_t esp8266_session(void);     /* tăng 1 mỗi lần đăng nhập lại thành công */
uint16_t esp8266_next_id(void);     /* mã bản tin Blynk tiếp theo (khác 0) */
/* Thêm byte (một hoặc nhiều bản tin Blynk) vào hàng đợi gửi. false nếu chưa online
 * hoặc hàng đợi đầy (bản tin bị bỏ, lần sau gửi lại). */
bool esp8266_queue(const uint8_t *data, unsigned length);
/* Lấy một lệnh ghi chân ảo nhận được từ app Blynk (nút bấm, công tắc). */
bool esp8266_take_write(int *pin, char *value, unsigned capacity);
#endif
