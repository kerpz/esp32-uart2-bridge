// Read-only port of Philip Bordado's ArduinoHondaOBD/hobd_elm.
#include "honda.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#ifndef HONDA_HOST_TEST
#include "driver/uart.h"
#include "freertos/task.h"
#include "uart2.h"

static bool transmit(const uint8_t *bytes, int n)
{
    return uart_flush_input(UART2_PORT) == ESP_OK &&
           uart_write_bytes(UART2_PORT, bytes, n) == n &&
           uart_wait_tx_done(UART2_PORT, pdMS_TO_TICKS(100)) == ESP_OK;
}

static bool receive(uint8_t *byte)
{
    return uart_read_bytes(UART2_PORT, byte, 1, pdMS_TO_TICKS(50)) == 1;
}
#endif

static bool read_dlc(honda_session_t *s, uint8_t addr, int count, uint8_t *out)
{
    static const uint8_t init[] = {0x68,0x6a,0xf5,0xaf,0xbf,0xb3,0xb2,0xc1,0xdb,0xb3,0xe9};
    if (!s->ready) {
        if (!transmit(init, sizeof init)) return false;
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    s->ready = false; // reinitialize on the next request after any failure
    uint8_t req[] = {0x20, 5, addr, count, -(0x25 + addr + count)};
    uint8_t frame[5];
    if (!transmit(req, sizeof req) || !receive(frame)) return false;
    if (frame[0] == req[0]) {
        for (int i = 1; i < 5; i++) {
            uint8_t echo;
            if (!receive(&echo) || echo != req[i]) return false;
        }
        if (!receive(frame)) return false;
    }
    if (frame[0] || !receive(frame+1) || frame[1] != count+3) return false;
    uint8_t sum = frame[1];
    for (int i = 2; i < count+3; i++) {
        if (!receive(frame+i)) return false;
        sum += frame[i];
    }
    if (sum) return false;
    memcpy(out, frame+2, count);
    s->ready = true;
    return true;
}

static int query(honda_session_t *s, unsigned key, uint8_t *out)
{
    static const struct { unsigned key; uint8_t addr, count; } map[] = {
        {0x0101,0x0b,1}, {0x0103,0x9a,2}, {0x0104,0x9c,1},
        {0x0105,0x10,1}, {0x0106,0x20,1}, {0x0107,0x22,1},
        {0x010b,0x12,1}, {0x010c,0x00,2}, {0x010d,0x02,1},
        {0x010e,0x26,1}, {0x010f,0x11,1}, {0x0111,0x14,1},
        {0x0114,0x15,1}, {0x0133,0x13,1}, {0x0142,0x17,1},
        {0x0145,0x28,1}, {0x2008,8,1}, {0x200b,11,1},
        {0x200c,12,1}, {0x200f,15,1}
    };
    out[0] = (key >> 8) + 0x40;
    out[1] = key;
    uint8_t *p = out + 2;
    switch (key) {
    case 0x0100: memcpy(p, "\xbe\x3e\xb0\x11", 4); return 6;
    case 0x0120: memcpy(p, "\x00\x00\x20\x01", 4); return 6;
    case 0x0140: memcpy(p, "\x48\x00\x00\x00", 4); return 6;
    case 0x0113: *p = 0x80; return 3;
    case 0x011c: *p = 1; return 3;
    }
    for (size_t i = 0; i < sizeof map / sizeof *map; i++) {
        if (map[i].key != key) continue;
        if (!read_dlc(s, map[i].addr, map[i].count, p)) return 0;
        switch (key) {
        case 0x0101: p[0] = (p[0] & 32) << 2; memset(p+1, 0, 3); return 6;
        case 0x0105: case 0x010f: p[0] += 40; break;
        case 0x0114: p[1] = 255; return 4;
        case 0x0142: {
            unsigned mv = p[0] * 100000u / 1045;
            p[0] = mv >> 8;
            p[1] = mv;
            return 4;
        }
        }
        return 2 + map[i].count;
    }
    return 0;
}

static const char *answer(honda_session_t *s, char *cmd, char *result)
{
    if (!strcmp(cmd,"ATZ") || !strcmp(cmd,"ATWS") || !strcmp(cmd,"ATD")) {
        *s = (honda_session_t){0};
        return !strcmp(cmd,"ATD") ? "OK" : "HOBD v1.0";
    }
    if (!strcmp(cmd,"ATI")) return "HOBD v1.0";
    if (!strcmp(cmd,"ATDP")) return "ISO 9141-2";
    if (!strcmp(cmd,"ATDPN")) return "3";
    if (!strncmp(cmd,"AT",2)) {
        if (strlen(cmd)==4 && (cmd[3]=='0' || cmd[3]=='1')) {
            bool on = cmd[3]=='1';
            switch (cmd[2]) {
            case 'E': s->echo = on; return "OK";
            case 'L': s->cr_only = !on; return "OK";
            case 'S': s->compact = !on; return "OK";
            case 'H': s->headers = on; return "OK";
            case 'M': return "OK";
            }
        }
        if (!strcmp(cmd,"ATSP0") || !strcmp(cmd,"ATSP3") ||
            !strcmp(cmd,"ATAT1") || !strcmp(cmd,"ATAT2")) return "OK";
        return "?";
    }
    size_t n = strlen(cmd);
    unsigned key;
    if ((n != 4 && !(n == 5 && cmd[4]=='1')) ||
        strspn(cmd,"0123456789ABCDEF") != n || sscanf(cmd,"%4x",&key)!=1)
        return "NO DATA";
    uint8_t bytes[9] = {0x48,0x6b,0x10};
    int len = query(s,key,bytes+3);
    if (!len) return "NO DATA";
    char *pos = result;
    for (int i = s->headers ? 0 : 3; i < len+3; i++) {
        if (pos != result && !s->compact) *pos++ = ' ';
        pos += sprintf(pos,"%02X",bytes[i]);
    }
    return result;
}

bool honda_feed(honda_session_t *s, int fd, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        uint8_t c = data[i];
        if (c == '\n' || c == ' ' || c == '\t') continue;
        if (c != '\r') {
            if (c < 33 || c > 126 || s->used >= sizeof s->line-1) s->invalid = true;
            else s->line[s->used++] = toupper(c);
            continue;
        }
        char cmd[64], result[32], reply[112];
        s->line[s->used] = 0;
        strcpy(cmd, s->invalid ? "?" : s->used ? s->line : s->last);
        if (!s->invalid) strcpy(s->last,cmd);
        bool echo = s->echo;
        const char *body = s->invalid ? "?" : answer(s,cmd,result);
        s->invalid = false;
        s->used = 0;
        int size = snprintf(reply,sizeof reply,"%s%s%s%s>",echo ? cmd : "",
                            echo ? "\r" : "",body,s->cr_only ? "\r" : "\r\n");
        for (int off = 0; off < size;) {
            int sent = send(fd,reply+off,size-off,0);
            if (sent <= 0) return false;
            off += sent;
        }
    }
    return true;
}
