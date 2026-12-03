#include "platform.h"
#include "app_model.h"
#include "sensors.h"
#include "max30102.h"
#include "dht11.h"
#include "command.h"
#include "mpu6050.h"
#include "esp8266.h"
#include "cloud.h"
#include "app_config.h"
#include <stdio.h>
#include <string.h>

app_model_t g_app;
I2C_HandleTypeDef hi2c1,hi2c2;
static uint32_t tick,bus_calls[3],tx_count;
static bool bus_ok=true;
static uint32_t fake_red18=0x013880U, fake_ir18=0x027100U;   /* mẫu FIFO giả: 16 bit = 20000 / 40000 */
static uint8_t max_regs[256],mpu_regs[256];
/* Báo có n mẫu mới trong FIFO giả rồi chạy driver một lần (n <= 16) */
static void feed_max(unsigned n,uint32_t at)
{
    max_regs[4]=(uint8_t)((max_regs[6]+n)&0x1FU); tick=at; max30102_task();
}
static char last_tx[600],rx[1024];
static unsigned last_tx_len;
static unsigned rx_head,rx_tail;
static unsigned checks;
static uint32_t sub_us,release_us;
static bool dht_driven_low,dht_respond=true;
static uint8_t dht_bytes[5]={55U,0U,25U,0U,80U};
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr,"FAIL line %u: %s\n",__LINE__,#x); return 1; } } while (0)
uint32_t HAL_GetTick(void) { return tick; }
uint32_t platform_cycles(void) { return tick*1000U+sub_us++; }
uint32_t platform_elapsed_us(uint32_t start) { return tick*1000U+sub_us++-start; }
void HAL_GPIO_WritePin(void *port,uint16_t pin,GPIO_PinState state)
{
    (void)port; (void)pin;
    if (state==GPIO_PIN_RESET) dht_driven_low=true;
    else if (dht_driven_low) { dht_driven_low=false; release_us=tick*1000U+sub_us; }
}
GPIO_PinState HAL_GPIO_ReadPin(void *port,uint16_t pin)
{
    (void)port; (void)pin;
    uint32_t dt=tick*1000U+sub_us++-release_us;
    if (dht_driven_low) return GPIO_PIN_RESET;
    if (!dht_respond || dt<30U) return GPIO_PIN_SET;
    if (dt<110U) return GPIO_PIN_RESET;
    if (dt<190U) return GPIO_PIN_SET;
    dt-=190U;
    for (unsigned bit=0;bit<40U;bit++) {
        uint32_t high=(dht_bytes[bit/8U]&(1U<<(7U-bit%8U))) ? 70U:26U;
        if (dt<50U) return GPIO_PIN_RESET;
        if (dt<50U+high) return GPIO_PIN_SET;
        dt-=50U+high;
    }
    return dt<50U ? GPIO_PIN_RESET:GPIO_PIN_SET;
}
bool platform_adc(uint16_t *raw) { if (!bus_ok) return false; *raw=1000U; return true; }
bool platform_i2c_init(unsigned bus) { bus_calls[bus]++; return bus_ok; }
uint32_t platform_i2c_error(I2C_HandleTypeDef *h) { (void)h; return bus_ok ? 0U : 4U; }
bool platform_i2c_probe(I2C_HandleTypeDef *h,uint8_t addr)
{ return bus_ok && ((h==&hi2c2 && addr==0x57U) || (h==&hi2c1 && addr==0x68U)); }
bool platform_read(I2C_HandleTypeDef *h,uint8_t addr,uint8_t reg,uint8_t *data,uint16_t n)
{
    if (!bus_ok) return false;
    if (h==&hi2c2 && addr==0x57U) {
        if (max_regs[255]==0x15U && reg==7U) {        /* MAX30102: 6 byte RED, IR 18 bit */
            for (unsigned i=0;i<n;i+=6U) {
                data[i]=(uint8_t)(fake_red18>>16); data[i+1U]=(uint8_t)(fake_red18>>8); data[i+2U]=(uint8_t)fake_red18;
                data[i+3U]=(uint8_t)(fake_ir18>>16); data[i+4U]=(uint8_t)(fake_ir18>>8); data[i+5U]=(uint8_t)fake_ir18;
            }
            max_regs[6]=max_regs[4];
        }
        else memcpy(data,max_regs+reg,n);
        return true;
    }
    if (h==&hi2c1 && addr==0x68U) { memcpy(data,mpu_regs+reg,n); return true; }
    return false;
}
bool platform_write(I2C_HandleTypeDef *h,uint8_t addr,uint8_t reg,uint8_t value)
{
    if (!bus_ok) return false;
    if (h==&hi2c2 && addr==0x57U) {
        max_regs[reg]=(reg==9U && value==0x40U)?0U:value; return true;   /* bit RESET tự xóa */
    }
    if (h==&hi2c1 && addr==0x68U) { mpu_regs[reg]=value; return true; }
    return false;
}
bool platform_send(unsigned port,const char *bytes,size_t n)
{
    if (port==1U) { memcpy(last_tx,bytes,n); last_tx[n]='\0'; last_tx_len=(unsigned)n; tx_count++; }
    return true;
}
int platform_receive(unsigned port)
{ if (port!=1U || rx_tail==rx_head) return -1; return (unsigned char)rx[rx_tail++]; }
void platform_log(const char *s) { (void)s; }
/* Giống mạch thật: khởi tạo lại UART thì bộ đếm lỗi UART về 0 */
void platform_esp_baud(uint32_t baud) { (void)baud; rx_head=rx_tail=0U; g_app.uart_errors=0U; }
void platform_watchdog_init(void) {}
void platform_watchdog_kick(void) {}
uint32_t platform_uart_errors(unsigned port) { (void)port; return g_app.uart_errors; }
uint32_t platform_uart_overflows(unsigned port) { (void)port; return g_app.rx_overflows; }
static void response(const char *s) { strcpy(rx,s); rx_tail=0U; rx_head=(unsigned)strlen(s); }
/* Server Blynk gửi một bản tin nhị phân: ESP đưa lên dạng "+IPD,<n>:<dữ liệu>" */
static void server_sends(const uint8_t *d,unsigned n)
{
    int h=snprintf(rx,sizeof(rx),"+IPD,%u:",n);
    memcpy(rx+h,d,n); rx_tail=0U; rx_head=(unsigned)h+n;
}
/* Tìm chuỗi byte trong lần gửi gần nhất */
static bool tx_has(const void *needle,unsigned n)
{
    for (unsigned i=0;i+n<=last_tx_len;i++) if (memcmp(last_tx+i,needle,n)==0) return true;
    return false;
}
/* Mô phỏng ESP: trả ">" cho CIPSEND, nhận dữ liệu, rồi "SEND OK" */
static unsigned flush_tx(void)
{
    esp8266_task();
    if (strncmp(last_tx,"AT+CIPSEND=",11U)!=0) return 0U;
    response(">"); esp8266_task();
    unsigned n=last_tx_len;
    response("SEND OK\r\n"); esp8266_task();
    return n;
}

int main(void)
{
    /* Sai Part ID -> không cấu hình, tăng đếm lỗi, chờ thử lại */
    max_regs[255]=0x00U;
    max30102_task(); CHECK(bus_calls[2]==0U);                  /* 500 ms đầu chưa gọi I2C (như code test) */
    tick=500U; max30102_task(); tick=0U; CHECK(g_app.max_diag_step==4U && g_app.max_diag_value==0U);
    CHECK(max_regs[9]==0U && !g_app.optical.valid && g_app.optical.errors==1U && g_app.max_part==0U);
    /* MAX30102 đúng mã */
    max_regs[255]=0x15U; tick=2500U; max30102_task();
    tick=2510U; max30102_task();
    CHECK(max_regs[0x0AU]==0x27U && max_regs[0x0CU]==APP_MAX30102_LED_PA && max_regs[0x0DU]==APP_MAX30102_LED_PA && max_regs[9]==3U);
    CHECK(g_app.max_part==0x15U);
    max_regs[4]=1U; tick=2520U; max30102_task();
    CHECK(g_app.optical.valid && g_app.ir_raw==40000U && g_app.red_raw==20000U);
    CHECK(g_app.max_led_red==APP_MAX30102_LED_PA && g_app.max_led_ir==APP_MAX30102_LED_PA);
    /* AGC đánh giá theo khối 25 mẫu; đã có 1 mẫu ở trên, thêm 24 mẫu bão hòa (18 bit đầy):
       trung bình khối gần 65535 -> giảm dòng cả hai LED 1/4 */
    fake_red18=fake_ir18=0x3FFFFU;
    feed_max(16U,2521U); feed_max(8U,2522U);
    CHECK(max_regs[0x0CU]==APP_MAX30102_LED_PA*3U/4U && max_regs[0x0DU]==APP_MAX30102_LED_PA*3U/4U);
    CHECK(g_app.max_led_ir==APP_MAX30102_LED_PA*3U/4U && g_app.optical.valid);
    /* Có tiếp xúc nhưng tín hiệu yếu (16 bit = 10000), đủ một khối 25 mẫu -> tăng dòng 1/3 */
    fake_red18=fake_ir18=40000U;
    feed_max(16U,2523U); feed_max(9U,2524U);
    CHECK(max_regs[0x0CU]==(APP_MAX30102_LED_PA*3U/4U)*4U/3U+1U && g_app.ir_raw==10000U);
    /* Không có gì che cảm biến (16 bit = 500) cả một khối -> giữ nguyên dòng */
    uint8_t held=max_regs[0x0CU]; fake_red18=fake_ir18=2000U;
    feed_max(16U,2525U); feed_max(9U,2526U);
    CHECK(max_regs[0x0CU]==held && max_regs[0x0DU]==held && !g_app.finger);
    fake_red18=0x013880U; fake_ir18=0x027100U;
    max_regs[5]=1U; tick=2530U; max30102_task();
    CHECK(!g_app.optical.valid && g_app.fifo_overflows==1U && !g_app.hr_valid);
    bus_ok=false; tick=4530U; max30102_task();
    uint32_t before=bus_calls[2];
    for (tick=4540U;tick<5500U;tick+=10U) max30102_task();
    CHECK(bus_calls[2]==before);
    bus_ok=true; max_regs[5]=0U; tick=6530U; max30102_task();
    tick=6540U; max30102_task(); max_regs[4]=2U;
    tick=6550U; max30102_task(); CHECK(g_app.optical.valid);
    /* Quá 1.5 s không có mẫu mới -> coi như cảm biến đã ngừng */
    tick=8100U; max30102_task(); CHECK(!g_app.optical.valid);
    /* MAX30100 (Part ID 0x11) không còn được hỗ trợ: bị từ chối như mọi mã sai khác */
    max_regs[255]=0x11U; tick=10100U; max30102_task();
    CHECK(g_app.max_part==0U && !g_app.optical.valid && max_regs[9]!=0x40U);
    tick=0U;

    mpu_regs[0x75]=0x68U; mpu_regs[0x3F]=0x08U; mpu_regs[0x40]=0U;   /* az = 1 g ở dải ±16g */
    mpu6050_init(); mpu6050_task(); tick+=100U; mpu6050_task();
    CHECK(mpu_regs[0x1B]==0x18U && mpu_regs[0x1C]==0x18U);   /* gyro 2000 độ/s, gia tốc ±16g */
    for (unsigned i=0;i<205U;i++) { tick+=10U; mpu6050_task(); }
    CHECK(mpu6050_is_ready() && AVM==2048U && !fall_flag && !collision_flag);
    /* Lắc 1.9 g (gật đầu mạnh): trước đây vượt ngưỡng cũ 1.83 g, giờ không được báo */
    mpu_regs[0x3F]=0x0FU; mpu_regs[0x40]=0x33U;
    tick+=10U; mpu6050_task(); CHECK(AVM==3891U && !mpu6050_is_collision_alarm());
    mpu_regs[0x3F]=0x08U; mpu_regs[0x40]=0U; tick+=10U; mpu6050_task();
    /* Va 16 g (một trục bão hòa) -> báo va chạm */
    mpu_regs[0x3B]=0x7F; mpu_regs[0x3C]=0xFF; mpu_regs[0x3F]=0U;
    tick+=10U; mpu6050_task(); CHECK(mpu6050_is_collision_alarm());
    bus_ok=false; tick+=10U; mpu6050_task(); CHECK(!mpu6050_is_ready());

    tick=9000U; sub_us=0U; dht11_task();
    tick=9020U; sub_us=0U; dht11_task();
    CHECK(g_app.environment.valid && g_app.temp_x10==250 && g_app.humidity_x10==550U);
    dht_bytes[4]=79U; tick=11230U; sub_us=0U; dht11_task();
    tick=11250U; sub_us=0U; dht11_task(); CHECK(!g_app.environment.valid);
    dht_respond=false; tick=13460U; sub_us=0U; dht11_task();
    tick=13480U; sub_us=0U; dht11_task(); CHECK(!g_app.environment.valid && sub_us<1000U);
    CHECK(g_app.environment.errors==2U);
    bus_ok=true; mq2_task(); CHECK(g_app.gas.valid && g_app.mq_raw==1000U);
    bus_ok=false; mq2_task(); CHECK(!g_app.gas.valid && g_app.gas.errors==1U);

    tick=15000U; esp8266_task(); tick=17001U; esp8266_task(); esp8266_task();
    CHECK(strcmp(last_tx,"AT\r\n")==0);
    tick=19100U; esp8266_task(); CHECK(g_app.network_retries==1U);
    tick=24101U; esp8266_task(); esp8266_task(); CHECK(tx_count==2U);
    response("+IPD,4:OK\r\n"); esp8266_task(); CHECK(!g_app.network_ready);
    response("OK\r\n"); esp8266_task(); CHECK(!g_app.network_ready && g_app.wifi_enabled);
    const char *commands[]={"ATE0\r\n","AT+CWMODE=1\r\n",
        "AT+CWJAP=\"host-test\",\"fake-test-password\"\r\n","AT+CIPMUX=0\r\n",
        "AT+CIPMODE=0\r\n","AT+CIPCLOSE\r\n","AT+CIPSTART=\"TCP\",\"sgp1.blynk.cloud\",80\r\n"};
    for (unsigned i=0;i<7U;i++) {
        esp8266_task(); CHECK(strcmp(last_tx,commands[i])==0);
        if (i==2U) {
            /* STM32 vừa reset mà ESP còn giữ TCP cũ: vào lại Wi-Fi thì ESP báo CLOSED cho kết nối cũ.
               Phải bỏ qua và tiếp tục chờ CWJAP xong (lỗi cũ: bỏ dở CWJAP rồi kẹt mãi). */
            uint32_t retries=g_app.network_retries, sent=tx_count;
            response("CLOSED\r\nWIFI DISCONNECT\r\n"); esp8266_task();
            CHECK(g_app.network_retries==retries && tx_count==sent);
            response("WIFI CONNECTED\r\nWIFI GOT IP\r\nOK\r\n"); esp8266_task();
        } else if (i==6U) {
            /* ESP còn bận ("busy p..."): không coi là lỗi, chờ 1 s rồi gửi lại đúng lệnh đó */
            uint32_t retries=g_app.network_retries, sent=tx_count;
            response("busy p...\r\n"); esp8266_task(); esp8266_task();
            CHECK(g_app.network_retries==retries && tx_count==sent);
            tick+=1001U; esp8266_task();
            CHECK(tx_count==sent+1U && strcmp(last_tx,commands[6])==0 && g_app.network_retries==retries);
            response("CONNECT\r\n\r\nOK\r\n"); esp8266_task();
        } else {
            response(i==5U ? "CLOSED\r\nERROR\r\n":"OK\r\n"); esp8266_task();
        }
    }
    /* TCP đã mở: gửi bản tin đăng nhập [29][id][32][token], chưa online */
    CHECK(!g_app.network_ready && !esp8266_online());
    const char *token="test-token-0123456789abcdefghijk";
    unsigned sent=flush_tx();
    CHECK(sent==5U+32U && (uint8_t)last_tx[0]==29U && (uint8_t)last_tx[4]==32U && memcmp(last_tx+5,token,32U)==0);
    uint16_t login_id=(uint16_t)(((uint8_t)last_tx[1]<<8)|(uint8_t)last_tx[2]);
    CHECK(!esp8266_queue((const uint8_t *)"x",1U));            /* chưa online: không cho gửi dữ liệu */
    /* Server trả lời OK -> online, gửi thông tin thiết bị */
    const uint8_t ok[]={0,(uint8_t)(login_id>>8),(uint8_t)login_id,0,200};
    server_sends(ok,5U); esp8266_task();
    CHECK(g_app.network_ready && esp8266_online() && esp8266_session()==1U);
    flush_tx(); CHECK((uint8_t)last_tx[0]==17U && tx_has("tmpl\0TMPLtest",13U));
    /* cloud_task gửi các datastream: mã cảnh báo V7, trạng thái V8, nhiệt độ V0 = 25.0 */
    tick+=1000U; cloud_task(); flush_tx();
    CHECK(tx_has("vw\0" "7\0",5U) && tx_has("vw\0" "8\0",5U) && tx_has("vw\0" "10\0" "0",7U));
    /* Không đổi gì: lần sau không gửi lại (tiết kiệm tin nhắn) */
    tick+=1000U; cloud_task(); unsigned before_tx=tx_count; esp8266_task(); CHECK(tx_count==before_tx);
    /* App bấm nút V11 (giả lập ngã) và bật công tắc V10 (LED) */
    const uint8_t v11[]={20,0,9,0,7,'v','w',0,'1','1',0,'1'};
    server_sends(v11,sizeof(v11)); esp8266_task(); cloud_task();
    CHECK(g_app.sim_motion_request);
    const uint8_t v10[]={20,0,10,0,7,'v','w',0,'1','0',0,'1'};
    server_sends(v10,sizeof(v10)); esp8266_task(); cloud_task();
    CHECK(g_app.base_led);
    /* Công tắc giả lập nhịp tim V14: bật -> cờ sim_vitals, mũ gửi lại trạng thái 1; tắt -> 0 */
    flush_tx(); flush_tx();                                    /* gửi hết phần đang chờ của V10 */
    const uint8_t v14_on[]={20,0,11,0,7,'v','w',0,'1','4',0,'1'};
    server_sends(v14_on,sizeof(v14_on)); esp8266_task(); cloud_task(); flush_tx();
    CHECK(g_app.sim_vitals && tx_has("vw\0" "14\0" "1",7U));
    const uint8_t v14_off[]={20,0,12,0,7,'v','w',0,'1','4',0,'0'};
    server_sends(v14_off,sizeof(v14_off)); esp8266_task(); cloud_task(); flush_tx();
    CHECK(!g_app.sim_vitals && tx_has("vw\0" "14\0" "0",7U));
    /* Cảnh báo mới -> gửi V7 ngay và sự kiện fall_alarm (thông báo điện thoại) */
    g_app.alarm=ALARM_MOTION; tick+=100U; cloud_task(); flush_tx();
    CHECK(tx_has("vw\0" "7\0" "1",6U) && tx_has("fall_alarm",10U) && (uint8_t)last_tx[0]!=0U);
    CHECK(tx_has("vw\0" "9\0" "1",6U));                       /* "Trang thai nga" = 1 */
    /* Có khói trong lúc đang báo ngã: "Canh bao khoi" V15 vẫn gửi 1 ngay */
    g_app.smoke_alarm=true; tick+=100U; cloud_task(); flush_tx();
    CHECK(tx_has("vw\0" "15\0" "1",7U));
    /* Server ping -> trả lời OK cùng mã bản tin */
    const uint8_t ping[]={6,0x12,0x34,0,0};
    server_sends(ping,5U); esp8266_task(); flush_tx();
    const uint8_t pong[]={0,0x12,0x34,0,200}; CHECK(tx_has(pong,5U));
    /* Im lặng 10 s -> tự gửi ping giữ kết nối */
    tick+=10001U; flush_tx(); CHECK(last_tx_len==5U && (uint8_t)last_tx[0]==6U);
    /* Nhiễu UART khi đang online -> chỉ mở lại TCP sau 1 s, không gửi lại AT / CWJAP */
    uint32_t r0=g_app.network_retries;
    g_app.uart_errors++; esp8266_task();
    CHECK(!g_app.network_ready && g_app.network_retries==r0+1U);
    tick+=1001U; esp8266_task(); esp8266_task(); CHECK(strcmp(last_tx,"AT+CIPCLOSE\r\n")==0);
    response("OK\r\n"); esp8266_task(); esp8266_task(); CHECK(strncmp(last_tx,"AT+CIPSTART=",12U)==0);
    response("CONNECT\r\n\r\nOK\r\n"); esp8266_task(); flush_tx(); CHECK((uint8_t)last_tx[0]==29U);
    login_id=(uint16_t)(((uint8_t)last_tx[1]<<8)|(uint8_t)last_tx[2]);
    const uint8_t ok2[]={0,(uint8_t)(login_id>>8),(uint8_t)login_id,0,200};
    server_sends(ok2,5U); esp8266_task(); flush_tx();
    CHECK(esp8266_online() && esp8266_session()==2U && g_app.network_retries==r0+1U);
    /* Server đóng TCP -> chỉ mở lại TCP (không vào lại Wi-Fi), token sai -> offline */
    uint32_t retries=g_app.network_retries;
    response("CLOSED\r\n"); esp8266_task();
    CHECK(!g_app.network_ready && g_app.network_retries==retries+1U);
    tick+=3001U; esp8266_task(); esp8266_task(); CHECK(strcmp(last_tx,"AT+CIPCLOSE\r\n")==0);
    response("ERROR\r\n"); esp8266_task(); esp8266_task();
    CHECK(strcmp(last_tx,"AT+CIPSTART=\"TCP\",\"sgp1.blynk.cloud\",80\r\n")==0);
    response("CONNECT\r\n\r\nOK\r\n"); esp8266_task(); flush_tx();
    login_id=(uint16_t)(((uint8_t)last_tx[1]<<8)|(uint8_t)last_tx[2]);
    CHECK((uint8_t)last_tx[0]==29U);
    const uint8_t bad[]={0,(uint8_t)(login_id>>8),(uint8_t)login_id,0,9};
    server_sends(bad,5U); esp8266_task();
    CHECK(!g_app.network_ready && !esp8266_online() && esp8266_session()==2U);
    /* Khi offline, cloud_task không gửi gì và mũ vẫn chạy bình thường */
    before_tx=tx_count; cloud_task(); esp8266_task(); CHECK(tx_count==before_tx);
    /* Nhiễu UART lúc đang chạy lệnh AT -> làm lại từ AT sau 5 s. Khởi tạo lại UART đưa bộ đếm
       lỗi về 0, không được hiểu nhầm là lỗi mới (lỗi cũ: thử lại lần 2 và đổi sai baud) */
    tick+=60001U; esp8266_task(); esp8266_task(); CHECK(strcmp(last_tx,"AT+CIPCLOSE\r\n")==0);
    uint32_t r1=g_app.network_retries;
    g_app.uart_errors++; esp8266_task(); CHECK(g_app.network_retries==r1+1U);
    tick+=5001U; esp8266_task(); esp8266_task(); esp8266_task();
    CHECK(strcmp(last_tx,"AT\r\n")==0 && g_app.network_retries==r1+1U);
    response("OK\r\n"); esp8266_task(); esp8266_task(); CHECK(strcmp(last_tx,"ATE0\r\n")==0);
    printf("PASS: %u driver checks (MAX30102 ID/config/FIFO/retry, MPU collision/calibration, DHT frames/timeouts, ADC, ESP-AT + Blynk session)\n",checks);
    return 0;
}
