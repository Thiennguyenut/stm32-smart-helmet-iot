#ifndef CLOUD_H
#define CLOUD_H
/* Đồng bộ dữ liệu của mũ với app Blynk IoT (gọi mỗi APP_CLOUD_PERIOD_MS):
 *  - gửi các datastream khi giá trị đổi đáng kể / định kỳ (xem app_config.h),
 *  - gửi cảnh báo ngay và tạo sự kiện để điện thoại hiện thông báo,
 *  - nhận lệnh từ công tắc / nút trên app (LED, giả lập ngã, giả lập khói, tắt cảnh báo). */
void cloud_task(void);

/* Chuỗi trạng thái hiển thị trên app (dùng cả cho lệnh "status" trên UART). */
const char *cloud_status_text(char *out, unsigned capacity);
#endif
