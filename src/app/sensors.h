#ifndef SENSORS_H
#define SENSORS_H
void sensors_init(void);
void motion_task(void);   /* MPU6050, mỗi 10 ms */
void mq2_task(void);      /* ADC MQ-2, mỗi 100 ms */
#endif
