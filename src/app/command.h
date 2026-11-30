#ifndef COMMAND_H
#define COMMAND_H
#include <stdbool.h>
/* Xử lý một lệnh dạng chữ từ cổng UART1 hoặc từ máy chủ TCP.
 * Trả về false nếu lệnh không hợp lệ. */
bool app_command(const char *line);
#endif
