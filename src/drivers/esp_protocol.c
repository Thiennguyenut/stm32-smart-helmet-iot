#include "esp_protocol.h"
#include <string.h>

void esp_parser_reset(esp_parser_t *p) { memset(p,0,sizeof(*p)); }

/* Thêm dấu "\" trước " \ , để đưa SSID / mật khẩu / tên máy chủ vào lệnh AT. */
bool esp_at_quote(char *out,unsigned cap,const char *in)
{
    unsigned n=0;
    for (;*in;in++) {
        unsigned char c=(unsigned char)*in;
        if (c<32U || c>126U) return false;
        if (c=='"' || c=='\\' || c==',') {
            if (n+1U>=cap) return false;
            out[n++]='\\';
        }
        if (n+1U>=cap) return false;
        out[n++]=(char)c;
    }
    if (n>=cap) return false;
    out[n]='\0'; return true;
}

bool esp_parser_feed(esp_parser_t *p,uint8_t c)
{
    if (p->payload_remaining) {            /* đang nhận dữ liệu TCP: chuyển cho Blynk */
        p->payload_remaining--;
        return blynk_rx_feed(&p->rx,c);
    }
    if (c=='\r') return false;
    if (c=='>' && p->used==0U && !p->discard) { p->events|=ESP_PROMPT; return false; }
    if (c=='\n') {
        p->line[p->used]='\0';
        if (!p->discard) {
            if (p->used > 0U) p->events|=ESP_ANY;
            if (strcmp(p->line,"OK")==0) p->events|=ESP_OK;
            else if (strncmp(p->line,"busy",4U)==0) p->events|=ESP_BUSY;
            else if (strcmp(p->line,"ERROR")==0 || strcmp(p->line,"FAIL")==0 ||
                     strcmp(p->line,"SEND FAIL")==0) p->events|=ESP_ERROR;
            else if (strcmp(p->line,"SEND OK")==0) p->events|=ESP_SENT;
            else if (strcmp(p->line,"CLOSED")==0) p->events|=ESP_CLOSED;
            else if (strcmp(p->line,"WIFI DISCONNECT")==0) p->events|=ESP_DISCONNECTED;
            else if (strcmp(p->line,"ready")==0) p->events|=ESP_READY;
        }
        p->used=0U; p->discard=false; return false;
    }
    if (c==':' && !p->discard && p->used>5U && memcmp(p->line,"+IPD,",5U)==0) {
        uint32_t length=0U;
        bool valid=true;
        for (unsigned i=5U;i<p->used;i++) {
            if (p->line[i]<'0' || p->line[i]>'9') { valid=false; break; }
            length=length*10U+(unsigned)(p->line[i]-'0');
            if (length>65535U) { valid=false; break; }
        }
        if (!valid) { p->events|=ESP_OVERFLOW; p->discard=true; return false; }
        p->payload_remaining=length; p->used=0U; return false;
    }
    if (c<32U || c>126U) p->discard=true;
    if (p->used+1U>=sizeof(p->line)) { p->discard=true; p->events|=ESP_OVERFLOW; }
    if (!p->discard) p->line[p->used++]=(char)c;
    return false;
}
