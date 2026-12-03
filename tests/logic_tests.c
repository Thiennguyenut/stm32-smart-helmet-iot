#include "app_logic.h"
#include "app_config.h"
#include "esp_protocol.h"
#include "blynk_protocol.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr,"FAIL line %u: %s\n",__LINE__,#x); return 1; } } while (0)
static void feed(esp_parser_t *p,const char *text)
{ for (;*text;text++) esp_parser_feed(p,(uint8_t)*text); }
/* Nạp n byte nhị phân; trả về số bản tin Blynk nhận đủ */
static unsigned feed_bin(esp_parser_t *p,const uint8_t *d,unsigned n)
{ unsigned msgs=0; for (unsigned i=0;i<n;i++) msgs+=esp_parser_feed(p,d[i]) ? 1U:0U; return msgs; }

int main(void)
{
    app_model_t m={0}; alarm_state_t a={0};
    m.motion.valid=m.optical.valid=m.environment.valid=m.gas.valid=true;
    m.mq_calibrated=true;
    alarm_evaluate(&a,&m,0U);
    CHECK(m.alarm==0U && !m.led_out && !m.led_in);
    m.smoke=true; m.collision=true;
    alarm_evaluate(&a,&m,100U);
    CHECK(m.alarm==1U && m.led_out && m.led_in);
    m.smoke=m.collision=false;
    alarm_evaluate(&a,&m,15099U); CHECK(m.alarm==1U);
    alarm_evaluate(&a,&m,15100U); CHECK(m.alarm==3U);
    memset(&a,0,sizeof(a));
    m.fall=true;
    alarm_evaluate(&a,&m,UINT32_MAX-1000U); m.fall=false;
    alarm_evaluate(&a,&m,200U); CHECK(m.alarm==1U);
    alarm_evaluate(&a,&m,14000U); CHECK(m.alarm==3U);
    m.base_led=true; alarm_evaluate(&a,&m,14001U); CHECK(!m.led_out && m.led_in);
    m.smoke=true; alarm_evaluate(&a,&m,14002U); CHECK(m.alarm==2U && m.led_out && !m.led_in);
    m.smoke=false; memset(&a,0,sizeof(a));
    m.motion.updated_ms=m.optical.updated_ms=m.environment.updated_ms=m.gas.updated_ms=14003U;
    alarm_evaluate(&a,&m,14003U); CHECK(m.alarm==0U && m.led_out && m.led_in);
    /* Ngã giả lập bằng lệnh: được giữ như ngã thật, tắt bằng lệnh "clear" */
    m.sim_motion_request=true; alarm_evaluate(&a,&m,14004U);
    CHECK(m.alarm==ALARM_MOTION && !m.sim_motion_request);
    alarm_evaluate(&a,&m,14100U); CHECK(m.alarm==ALARM_MOTION);
    m.clear_request=true; alarm_evaluate(&a,&m,14101U); CHECK(m.alarm==ALARM_NONE && !m.clear_request);
    m.sim_smoke_request=true; alarm_evaluate(&a,&m,14102U); CHECK(m.alarm==ALARM_SMOKE && m.led_out && !m.led_in);
    m.motion.updated_ms=m.optical.updated_ms=m.environment.updated_ms=m.gas.updated_ms=14102U;
    char pretty[300]; CHECK(status_format(pretty,sizeof(pretty),&m,14102U)>0);
    CHECK(strstr(pretty,"ALARM=2 SMOKE")!=NULL && strstr(pretty,"HR=--")!=NULL);
    CHECK(status_format(pretty,10U,&m,14102U)==-1 && pretty[0]=='\0');
    CHECK(m.smoke_alarm);
    /* Khói và ngã cùng lúc: mã cảnh báo chung hiện ngã (ưu tiên) nhưng cờ khói (V8) vẫn bật;
       hết 5 s giữ thì cờ khói tắt */
    m.sim_motion_request=true; alarm_evaluate(&a,&m,14103U);
    CHECK(m.alarm==ALARM_MOTION && m.smoke_alarm);
    alarm_evaluate(&a,&m,14102U+APP_SMOKE_HOLD_MS); CHECK(!m.smoke_alarm && m.alarm==ALARM_MOTION);
    char x10[12]; format_x10(x10,sizeof(x10),true,-45); CHECK(strcmp(x10,"-4.5")==0);
    format_x10(x10,sizeof(x10),false,253); CHECK(strcmp(x10,"--")==0);

    gas_filter_t g={0}; memset(&m,0,sizeof(m));
    gas_update(&g,&m,1000U,0U); CHECK(!m.mq_calibrated && !m.smoke);
    for (unsigned i=0;i<100U;i++) gas_update(&g,&m,1000U,APP_MQ_WARMUP_MS+i*100U);
    CHECK(m.mq_calibrated && m.mq_index==100U);
    CHECK(m.mq_ao_mv>=1340U && m.mq_ao_mv<=1345U);
    for (unsigned i=0;i<30U;i++) gas_update(&g,&m,2500U,200000U+i*100U);
    CHECK(m.smoke);
    for (unsigned i=0;i<40U;i++) gas_update(&g,&m,1000U,210000U+i*100U);
    CHECK(!m.smoke);
    gas_update(&g,&m,4095U,220000U); CHECK(!m.gas.valid && m.gas.errors==1U);

    esp_parser_t p; esp_parser_reset(&p);
    feed(&p,"BROKEN_OK\r\n"); CHECK(p.events==ESP_ANY);
    p.events=0U; feed(&p,"OK\r\n"); CHECK(p.events==(ESP_OK|ESP_ANY));
    /* Chữ "OK" nằm trong dữ liệu TCP không được hiểu là phản hồi AT */
    esp_parser_reset(&p); feed(&p,"+IPD,4:OK\r\n"); CHECK(p.events==0U);

    /* ---- Giao thức Blynk ---- */
    uint8_t fr[128]; size_t fl;
    fl=blynk_frame(fr,sizeof(fr),BLYNK_CMD_HW_LOGIN,1U,"abc",3U);
    CHECK(fl==8U && fr[0]==29U && fr[1]==0U && fr[2]==1U && fr[3]==0U && fr[4]==3U && memcmp(fr+5,"abc",3U)==0);
    CHECK(blynk_frame(fr,6U,BLYNK_CMD_HW_LOGIN,1U,"abc",3U)==0U);
    fl=blynk_virtual_write(fr,sizeof(fr),0x0102U,8,"25.3");
    CHECK(fl==5U+9U && fr[0]==20U && fr[1]==1U && fr[2]==2U && fr[4]==9U && memcmp(fr+5,"vw\0" "8\0" "25.3",9U)==0);
    fl=blynk_event(fr,sizeof(fr),3U,"fall_alarm","Nga");
    CHECK(fl==5U+14U && fr[0]==64U && memcmp(fr+5,"fall_alarm\0Nga",14U)==0);
    CHECK(blynk_response(fr,sizeof(fr),0x1234U,200U)==5U && fr[0]==0U && fr[1]==0x12U && fr[2]==0x34U && fr[3]==0U && fr[4]==200U);
    /* Phản hồi đăng nhập OK đến qua "+IPD", chia làm 2 gói TCP */
    esp_parser_reset(&p);
    const uint8_t ok_a[]={'+','I','P','D',',','2',':',0x00,0x00};
    const uint8_t ok_b[]={'+','I','P','D',',','3',':',0x01,0x00,0xC8};
    CHECK(feed_bin(&p,ok_a,sizeof(ok_a))==0U);
    CHECK(feed_bin(&p,ok_b,sizeof(ok_b))==1U && p.rx.cmd==BLYNK_CMD_RESPONSE && p.rx.id==1U && p.rx.status==200U && p.events==0U);
    /* Hai bản tin trong một gói: ping từ server + app ghi V11 = 1 */
    const uint8_t two[]={'+','I','P','D',',','2','0',':', 6,0,7,0,0,  20,0,8,0,7,'v','w',0,'1','1',0,'1'};
    esp_parser_reset(&p);
    unsigned got=0; int pin=-1; const char *val=NULL; bool saw_ping=false;
    for (unsigned i=0;i<sizeof(two);i++) if (esp_parser_feed(&p,two[i])) {
        got++;
        if (p.rx.cmd==BLYNK_CMD_PING && p.rx.id==7U) saw_ping=true;
        if (blynk_parse_virtual_write(&p.rx,&pin,&val)) CHECK(pin==11 && strcmp(val,"1")==0);
    }
    CHECK(got==2U && saw_ping && pin==11);
    /* Thân quá dài bị cắt: không được hiểu là lệnh hợp lệ */
    blynk_rx_t brx; blynk_rx_reset(&brx);
    const uint8_t hdr[]={20,0,1,0,200};
    for (unsigned i=0;i<5U;i++) blynk_rx_feed(&brx,hdr[i]);
    bool done=false; for (unsigned i=0;i<200U;i++) done=blynk_rx_feed(&brx,(uint8_t)(i==0?'v':i==1?'w':0));
    CHECK(done && brx.body_truncated && !blynk_parse_virtual_write(&brx,&pin,&val));
    /* Thân không phải "vw" thì bỏ qua */
    blynk_rx_reset(&brx);
    const uint8_t dw[]={20,0,1,0,6,'d','w',0,'1','3',0};
    for (unsigned i=0;i<sizeof(dw);i++) done=blynk_rx_feed(&brx,dw[i]);
    CHECK(done && !blynk_parse_virtual_write(&brx,&pin,&val));
    esp_parser_reset(&p); feed(&p,"ERROR\r\n"); CHECK(p.events==(ESP_ERROR|ESP_ANY));
    esp_parser_reset(&p); feed(&p,"busy p...\r\n"); CHECK(p.events==(ESP_BUSY|ESP_ANY));
    esp_parser_reset(&p); feed(&p,">\r\nSEND OK\r\n"); CHECK(p.events==(ESP_PROMPT|ESP_SENT|ESP_ANY));
    esp_parser_reset(&p); for (unsigned i=0;i<250U;i++) esp_parser_feed(&p,'A');
    feed(&p,"OK\r\n"); CHECK((p.events&ESP_OVERFLOW)!=0U && !(p.events&ESP_OK));
    esp_parser_reset(&p); feed(&p,"+IPD,99999999999999999:"); CHECK(p.events&ESP_OVERFLOW);
    char quote[50]; CHECK(esp_at_quote(quote,sizeof(quote),"ab,\"c\\"));
    CHECK(strcmp(quote,"ab\\,\\\"c\\\\")==0);
    CHECK(!esp_at_quote(quote,2U,"long") && !esp_at_quote(quote,sizeof(quote),"bad\n"));

    ppg_state_t pp; ppg_reset(&pp,&m);
    for (unsigned i=0;i<500U;i++) {
        float sine=sinf(6.283185307f*1.2f*(float)i/100.0f);
        ppg_push(&pp,&m,(uint16_t)(40000.0f+400.0f*sine),(uint16_t)(20000.0f+100.0f*sine));
    }
    CHECK(m.hr_valid && m.hr>=69U && m.hr<=75U);
    CHECK(m.spo2_valid && m.spo2_x10>=965U && m.spo2_x10<=985U);
    /* Nhịp yếu (dao động 0.07% mức nền): vẫn ra nhịp tim nhưng không báo SpO2 sai */
    ppg_state_t weak; ppg_reset(&weak,&m);
    for (unsigned i=0;i<500U;i++) {
        float sine=sinf(6.283185307f*1.2f*(float)i/100.0f);
        ppg_push(&weak,&m,(uint16_t)(40000.0f+40.0f*sine),(uint16_t)(20000.0f+15.0f*sine));
    }
    CHECK(m.hr_valid && m.hr>=69U && m.hr<=75U && !m.spo2_valid);
    /* một gai nhiễu thì giữ cửa sổ; APP_MAX_BAD_SAMPLES mẫu lỗi liên tiếp thì xóa */
    ppg_push(&pp,&m,0U,0U); CHECK(m.finger && m.hr_valid && pp.count==400U);
    for (unsigned i=1;i<APP_MAX_BAD_SAMPLES-1U;i++) ppg_push(&pp,&m,0U,0U);
    CHECK(m.finger && pp.count==400U);
    ppg_push(&pp,&m,40000U,20000U); CHECK(pp.bad_count==0U && m.finger);
    for (unsigned i=0;i<APP_MAX_BAD_SAMPLES;i++) ppg_push(&pp,&m,0U,0U);
    CHECK(!m.finger && !m.hr_valid && !m.spo2_valid && pp.count==0U);
    for (unsigned i=0;i<500U;i++) ppg_push(&pp,&m,40000U,20000U);
    CHECK(!m.hr_valid && !m.spo2_valid);
    for (unsigned i=0;i<450U;i++) ppg_push(&pp,&m,65535U,65535U);
    CHECK(!m.finger && !m.hr_valid);
    /* Giả lập nhịp tim / SpO2: 8 s đầu chưa có số; sau đó luôn trong dải người bình thường,
       mỗi lần cập nhật đổi tối đa 1 bpm / 0.3 %, và có thay đổi (không đứng yên một số) */
    vitals_sim_t vs; memset(&vs,0,sizeof(vs)); memset(&m,0,sizeof(m));
    vitals_sim_apply(&vs,&m,5000U); CHECK(!m.hr_valid && !m.spo2_valid && m.hr==0U);
    vitals_sim_apply(&vs,&m,12999U); CHECK(!m.hr_valid);
    unsigned hr_lo=999U, hr_hi=0U, prev_hr=0U, prev_sp=0U, bad=0U;
    for (uint32_t t=13000U;t<13000U+600000U;t+=100U) {   /* 10 phút, gọi mỗi 100 ms */
        vitals_sim_apply(&vs,&m,t);
        if (!m.hr_valid || !m.spo2_valid || m.hr<68U || m.hr>80U || m.spo2_x10<955U || m.spo2_x10>990U) bad++;
        if (prev_hr && (m.hr>prev_hr+1U || m.hr+1U<prev_hr)) bad++;
        if (prev_sp && (m.spo2_x10>prev_sp+3U || m.spo2_x10+3U<prev_sp)) bad++;
        prev_hr=m.hr; prev_sp=m.spo2_x10;
        if (m.hr<hr_lo) hr_lo=m.hr;
        if (m.hr>hr_hi) hr_hi=m.hr;
    }
    CHECK(bad==0U && hr_hi-hr_lo>=4U);
    printf("PASS: %u logic checks (alarm/wrap, MQ hysteresis, status text, AT framing, Blynk protocol, synthetic PPG, simulated vitals)\n",checks);
    return 0;
}
