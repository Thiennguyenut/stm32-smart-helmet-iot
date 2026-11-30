#ifndef MAX30102_H
#define MAX30102_H
/* Cảm biến nhịp tim / SpO2 MAX30102 trên I2C2 (PB10/PB11), địa chỉ 0x57, Part ID 0x15. */
void max30102_task(void);   /* gọi mỗi 10 ms */
#endif
