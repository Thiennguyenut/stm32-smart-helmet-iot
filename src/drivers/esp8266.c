#include "esp8266.h"
#include "esp_protocol.h"
#include "blynk_protocol.h"
#include "platform.h"
#include "app_model.h"
#include "app_config.h"
#include <stdio.h>
#include <string.h>

/* Trạng thái tầng lệnh AT */
typedef enum { NET_BOOT, NET_COMMAND, NET_WAIT, NET_IDLE, NET_PROMPT, NET_SEND_WAIT,
               NET_BACKOFF, NET_DISABLED } net_state_t;
/* Trạng thái phiên Blynk (chỉ có nghĩa khi TCP đã mở, state >= NET_IDLE) */
typedef enum { BLYNK_OFFLINE, BLYNK_LOGIN_WAIT, BLYNK_ONLINE } blynk_state_t;

#define STEP_FIRST 0U      /* AT: bắt đầu lại từ đầu (thử lại cả tốc độ baud) */
#define STEP_TCP   6U      /* CIPCLOSE rồi CIPSTART: chỉ mở lại kết nối TCP */
#define STEP_LAST  7U

static net_state_t state;
static blynk_state_t blynk;
static esp_parser_t parser;
static uint8_t step, resume_step, baud_index, tcp_failures;
static uint32_t deadline, login_deadline, last_tx_ms, session;
static uint32_t seen_uart_errors, seen_overflows;
static uint16_t msg_id, login_id;
static bool started;
/* heard: ESP đã trả lời ít nhất một dòng kể từ lần đổi baud gần nhất (baud đang đúng).
   busy_count / cmd_not_before: ESP báo "busy" thì chờ 1 s rồi gửi lại đúng lệnh đó. */
static bool heard;
static uint8_t busy_count;
static uint32_t cmd_not_before;

static uint8_t queue_buf[512];         /* bản tin chờ gửi */
static unsigned queue_len;
static uint8_t inflight[512];          /* bản tin đang gửi bằng AT+CIPSEND */
static unsigned inflight_len;

static char host[64] = BLYNK_HOST;     /* có thể đổi khi server gửi REDIRECT */
static unsigned port = BLYNK_PORT;

/* Hàng đợi nhỏ cho lệnh ghi chân ảo nhận từ app */
typedef struct { int pin; char value[24]; } write_t;
static write_t writes[4];
static uint8_t write_head, write_count;

uint16_t esp8266_next_id(void)
{
    if (++msg_id == 0U) msg_id = 1U;
    return msg_id;
}
bool esp8266_online(void) { return blynk == BLYNK_ONLINE && state >= NET_IDLE && state <= NET_SEND_WAIT; }
uint32_t esp8266_session(void) { return session; }

static bool queue_raw(const uint8_t *data, unsigned length)
{
    if (length > sizeof(queue_buf) - queue_len) return false;
    memcpy(&queue_buf[queue_len], data, length);
    queue_len += length;
    return true;
}
bool esp8266_queue(const uint8_t *data, unsigned length)
{
    return esp8266_online() && queue_raw(data, length);
}

bool esp8266_take_write(int *pin, char *value, unsigned capacity)
{
    if (write_count == 0U || capacity == 0U) return false;
    write_t *w = &writes[write_head];
    *pin = w->pin;
    snprintf(value, capacity, "%s", w->value);
    write_head = (uint8_t)((write_head + 1U) % 4U);
    write_count--;
    return true;
}

static void go_offline(void)
{
    g_app.network_ready = false;
    blynk = BLYNK_OFFLINE;
    queue_len = inflight_len = 0U;
    esp_parser_reset(&parser);
}

/* Lỗi nặng (mất Wi-Fi, ESP khởi động lại...): làm lại từ lệnh AT sau 5 s. */
static void retry(uint32_t now)
{
    go_offline();
    g_app.network_retries++;
    /* Chỉ đổi baud khi ESP im lặng hoàn toàn. ESP có trả lời (kể cả "busy"/ERROR) nghĩa là
       baud đang đúng; đổi sai sang 9600 thì ESP sẽ không bao giờ hiểu lệnh nữa. */
    if (step == STEP_FIRST && !heard) baud_index ^= 1U;
    resume_step = STEP_FIRST;
    state = NET_BACKOFF; deadline = now + 5000U;
}

/* Chỉ mất kết nối TCP / đăng nhập lỗi: Wi-Fi vẫn còn, mở lại TCP sau delay ms. */
static void retry_tcp(uint32_t now, uint32_t delay)
{
    if (++tcp_failures >= 3U) {      /* 3 lần liền không được: có thể đã mất Wi-Fi, làm lại từ đầu */
        tcp_failures = 0U;
        step = STEP_TCP;             /* khác STEP_FIRST nên không đổi baud */
        retry(now);
        return;
    }
    go_offline();
    g_app.network_retries++;
    resume_step = STEP_TCP;
    state = NET_BACKOFF; deadline = now + delay;
}

static bool command(char *out, size_t cap)
{
    int n = 0;
    char ssid[72], password[136];
    switch (step) {
    case 0: n = snprintf(out, cap, "AT\r\n"); break;
    case 1: n = snprintf(out, cap, "ATE0\r\n"); break;
    case 2: n = snprintf(out, cap, "AT+CWMODE=1\r\n"); break;
    case 3:
        if (!esp_at_quote(ssid, sizeof(ssid), WIFI_SSID) ||
            !esp_at_quote(password, sizeof(password), WIFI_PASSWORD)) return false;
        n = snprintf(out, cap, "AT+CWJAP=\"%s\",\"%s\"\r\n", ssid, password); break;
    case 4: n = snprintf(out, cap, "AT+CIPMUX=0\r\n"); break;
    case 5: n = snprintf(out, cap, "AT+CIPMODE=0\r\n"); break;
    case 6: n = snprintf(out, cap, "AT+CIPCLOSE\r\n"); break;
    case 7:
        if (!esp_at_quote(ssid, sizeof(ssid), host)) return false;
        n = snprintf(out, cap, "AT+CIPSTART=\"TCP\",\"%s\",%u\r\n", ssid, port); break;
    default: return false;
    }
    return n > 0 && (size_t)n < cap;
}

/* Bắt đầu phiên Blynk ngay khi TCP vừa mở: gửi bản tin đăng nhập bằng auth token. */
static void start_login(uint32_t now)
{
    uint8_t frame[64];
    login_id = esp8266_next_id();
    size_t n = blynk_frame(frame, sizeof(frame), BLYNK_CMD_HW_LOGIN, login_id,
                           BLYNK_AUTH_TOKEN, strlen(BLYNK_AUTH_TOKEN));
    queue_len = 0U;
    (void)queue_raw(frame, (unsigned)n);
    blynk_rx_reset(&parser.rx);          /* bỏ byte rác còn sót từ kết nối trước */
    write_count = 0U;
    blynk = BLYNK_LOGIN_WAIT;
    login_deadline = now + 10000U;
}

/* Thông tin thiết bị gửi sau khi đăng nhập (giống thư viện Blynk): phiên bản,
 * chu kỳ heartbeat, kích thước bộ đệm nhận, tên thiết bị, template. */
static void send_info(void)
{
    static const char info[] =
        "ver\0" "1.0.0\0" "h-beat\0" "45\0" "buff-in\0" "96\0"
        "dev\0" "STM32F103C8\0" "tmpl\0" BLYNK_TEMPLATE_ID;
    uint8_t frame[96];
    size_t n = blynk_frame(frame, sizeof(frame), BLYNK_CMD_INTERNAL, esp8266_next_id(),
                           info, sizeof(info) - 1U);
    (void)queue_raw(frame, (unsigned)n);
}

static void handle_message(const blynk_rx_t *rx, uint32_t now)
{
    uint8_t frame[8];
    switch (rx->cmd) {
    case BLYNK_CMD_RESPONSE:
        if (blynk == BLYNK_LOGIN_WAIT && rx->id == login_id) {
            if (rx->status == BLYNK_STATUS_OK) {
                blynk = BLYNK_ONLINE;
                g_app.network_ready = true;
                session++;
                tcp_failures = 0U;
                platform_log("BLYNK,online\r\n");
                send_info();
            } else if (rx->status == BLYNK_STATUS_INVALID_TOKEN) {
                platform_log("BLYNK,invalid auth token or wrong server region\r\n");
                retry_tcp(now, 60000U);
            } else {
                platform_log("BLYNK,login rejected\r\n");
                retry_tcp(now, 10000U);
            }
        } else if (rx->status != BLYNK_STATUS_OK) {
            g_app.cloud_errors++;          /* vd vượt giới hạn tin nhắn, chân ảo chưa tạo */
        }
        break;
    case BLYNK_CMD_PING:                   /* server hỏi thăm: trả lời OK */
        if (blynk_response(frame, sizeof(frame), rx->id, BLYNK_STATUS_OK))
            (void)queue_raw(frame, 5U);
        break;
    case BLYNK_CMD_HARDWARE: {             /* app ghi chân ảo: nút bấm, công tắc */
        int pin; const char *value;
        if (blynk_parse_virtual_write(rx, &pin, &value) && write_count < 4U) {
            write_t *w = &writes[(write_head + write_count) % 4U];
            w->pin = pin;
            snprintf(w->value, sizeof(w->value), "%s", value);
            write_count++;
        }
        break;
    }
    case BLYNK_CMD_REDIRECT: {             /* thân = "<host>\0<port>" */
        const char *h = (const char *)rx->body;
        size_t hl = strlen(h);
        if (hl > 0U && hl < sizeof(host) && hl + 1U < rx->body_used) {
            memcpy(host, h, hl + 1U);
            unsigned p = 0U;
            for (const char *c = h + hl + 1U; *c >= '0' && *c <= '9'; c++) p = p * 10U + (unsigned)(*c - '0');
            port = p ? p : BLYNK_PORT;
            platform_log("BLYNK,redirect to another server\r\n");
            retry_tcp(now, 100U);
        }
        break;
    }
    default: break;                        /* các bản tin khác không dùng */
    }
}

void esp8266_task(void)
{
    uint32_t now = HAL_GetTick();
    if (!started) {
        started = true; deadline = now + 2000U;
        g_app.wifi_enabled = WIFI_SSID[0] != '\0' && BLYNK_AUTH_TOKEN[0] != '\0';
        platform_log(g_app.wifi_enabled ? "ESP,starting ESP-AT / Blynk\r\n"
            : "ESP,no SSID or Blynk token; AT probe only; edit config/user_config.private.h\r\n");
    }
    for (unsigned n = 0; n < 512U; n++) {
        int c = platform_receive(1U);
        if (c < 0) break;
        if (esp_parser_feed(&parser, (uint8_t)c)) {
            handle_message(&parser.rx, now);
            if (state == NET_BACKOFF) return;   /* handle_message vừa yêu cầu kết nối lại */
        }
    }
    uint16_t events = parser.events; parser.events = 0U;
    if (events & ESP_ANY) heard = true;
    uint32_t esp_errors = platform_uart_errors(1U);
    uint32_t esp_overflows = platform_uart_overflows(1U);
    if (esp_errors != seen_uart_errors || esp_overflows != seen_overflows) {
        seen_uart_errors = esp_errors;
        seen_overflows = esp_overflows;
        /* Một byte nhiễu khi phiên Blynk đang mở: chỉ mở lại TCP (Wi-Fi vẫn còn), không làm lại từ AT */
        if (state >= NET_IDLE && state <= NET_SEND_WAIT) { retry_tcp(now, 1000U); return; }
        if (state != NET_BOOT && state != NET_BACKOFF) { retry(now); return; }
    }
    if (state == NET_BACKOFF) {
        if (time_due(now, deadline)) {
            if (resume_step == STEP_FIRST) {
                platform_esp_baud(baud_index ? 9600U : 115200U); heard = false;
                /* Khởi tạo lại UART xóa bộ đếm lỗi về 0: đồng bộ lại, nếu không sẽ tưởng là lỗi mới */
                seen_uart_errors = platform_uart_errors(1U);
                seen_overflows = platform_uart_overflows(1U);
            }
            step = resume_step; esp_parser_reset(&parser); state = NET_COMMAND;
            busy_count = 0U; cmd_not_before = now;
        }
        return;
    }
    if (state == NET_DISABLED) return;
    bool unexpected_disconnect = (events & ESP_DISCONNECTED) && !(state == NET_WAIT && step == 3U);
    if (state != NET_BOOT && (unexpected_disconnect || (events & (ESP_OVERFLOW | ESP_READY)))) {
        retry(now); return;
    }
    /* "CLOSED" chỉ có nghĩa là mất kết nối Blynk khi phiên đang mở. Trong lúc đang vào lại
       Wi-Fi (vd STM32 vừa reset mà ESP vẫn giữ kết nối TCP cũ), ESP cũng báo CLOSED cho kết nối
       cũ: bỏ qua, không được bỏ dở bước AT+CWJAP. */
    if ((events & ESP_CLOSED) && state >= NET_IDLE && state <= NET_SEND_WAIT) {   /* server đóng TCP */
        platform_log("BLYNK,connection closed; reconnecting\r\n");
        retry_tcp(now, 3000U); return;
    }
    switch (state) {
    case NET_BOOT:
        if (time_due(now, deadline)) state = NET_COMMAND;
        break;
    case NET_COMMAND: {
        if (!time_due(now, cmd_not_before)) break;   /* đang chờ sau "busy" */
        char cmd[256];
        if (!command(cmd, sizeof(cmd))) {
            platform_log("ESP,invalid configuration\r\n"); state = NET_DISABLED; return;
        }
        if (platform_send(1U, cmd, strlen(cmd))) {
            state = NET_WAIT; deadline = now + (step == 3U ? 30000U : step == 7U ? 15000U : 2000U);
        }
        break;
    }
    case NET_WAIT:
        if ((events & ESP_BUSY) && !(events & ESP_OK)) {   /* ESP còn bận lệnh trước: gửi lại sau 1 s */
            if (++busy_count > 30U) { retry(now); break; }
            state = NET_COMMAND; cmd_not_before = now + 1000U;
            break;
        }
        if ((events & ESP_ERROR) && step != STEP_TCP) {
            if (step == STEP_LAST) retry_tcp(now, 5000U); else retry(now);
            break;
        }
        if ((events & ESP_OK) || (step == STEP_TCP && (events & ESP_ERROR))) {
            busy_count = 0U;
            if (step == 0U && !g_app.wifi_enabled) {
                platform_log("ESP,AT PASS; network disabled until SSID/token configured\r\n");
                state = NET_DISABLED; break;
            }
            if (++step > STEP_LAST) {
                state = NET_IDLE;
                platform_log("ESP,TCP connected; Blynk login\r\n");
                start_login(now);
            } else state = NET_COMMAND;
        } else if (time_due(now, deadline)) {
            if (step == STEP_LAST) retry_tcp(now, 5000U); else retry(now);
        }
        break;
    case NET_IDLE:
        if (blynk == BLYNK_LOGIN_WAIT && time_due(now, login_deadline)) {
            platform_log("BLYNK,login timeout\r\n");
            retry_tcp(now, 5000U); break;
        }
        /* Giữ kết nối: không gửi gì trong 10 s thì gửi ping (server đợi tối đa ~45 s) */
        if (blynk == BLYNK_ONLINE && queue_len == 0U && (uint32_t)(now - last_tx_ms) >= 10000U) {
            uint8_t ping[5];
            size_t n = blynk_frame(ping, sizeof(ping), BLYNK_CMD_PING, esp8266_next_id(), NULL, 0U);
            (void)queue_raw(ping, (unsigned)n);
        }
        if (queue_len) {
            memcpy(inflight, queue_buf, queue_len);
            inflight_len = queue_len; queue_len = 0U;
            char cmd[40]; int n = snprintf(cmd, sizeof(cmd), "AT+CIPSEND=%u\r\n", inflight_len);
            if (n > 0 && (size_t)n < sizeof(cmd) && platform_send(1U, cmd, (size_t)n)) {
                state = NET_PROMPT; deadline = now + 3000U;
            } else {                       /* UART bận: trả lại hàng đợi, lần sau gửi */
                queue_len = inflight_len; memcpy(queue_buf, inflight, queue_len); inflight_len = 0U;
            }
        }
        break;
    case NET_PROMPT:
        if (events & ESP_ERROR) { retry_tcp(now, 3000U); break; }
        if (events & ESP_PROMPT) {
            if (!platform_send(1U, (const char *)inflight, inflight_len)) { retry_tcp(now, 3000U); break; }
            state = NET_SEND_WAIT; deadline = now + 8000U;
        } else if (time_due(now, deadline)) retry_tcp(now, 3000U);
        break;
    case NET_SEND_WAIT:
        if (events & ESP_ERROR) { retry_tcp(now, 3000U); break; }
        if (events & ESP_SENT) { state = NET_IDLE; inflight_len = 0U; last_tx_ms = now; }
        else if (time_due(now, deadline)) retry_tcp(now, 3000U);
        break;
    default: break;
    }
}
