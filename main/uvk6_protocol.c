#include "uvk6_protocol.h"
#include <string.h>
uint16_t uvk6_crc(const uint8_t *data, size_t length)
{
    uint16_t crc = 0;
    while (length--) {
        crc ^= (uint16_t)*data++ << 8;
        for (int i = 0; i < 8; i++)
            crc = (uint16_t)((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0));
    }
    return crc;
}
void uvk6_version_request(uint8_t frame[16], uint32_t session)
{
    const uint8_t prefix[] = {0xab,0xcd,8,0,0x14,0x05,4,0};
    memcpy(frame,prefix,sizeof(prefix));
    for (int i=0;i<4;i++) frame[8+i]=(uint8_t)(session>>(8*i));
    uint16_t crc=uvk6_crc(frame+4,8);
    frame[12]=(uint8_t)crc; frame[13]=(uint8_t)(crc>>8);
    frame[14]=0xdc; frame[15]=0xba;
}
int uvk6_version_reply(const uint8_t *f,size_t n,char version[17])
{
    if (!f || !version || n != 48 || f[0]!=0xab || f[1]!=0xcd ||
        f[2]!=40 || f[3]!=0 || f[4]!=0x15 || f[5]!=0x05 ||
        f[6]!=36 || f[7]!=0 || f[44]!=0xff || f[45]!=0xff ||
        f[46]!=0xdc || f[47]!=0xba) return -1;
    memcpy(version,f+8,16); version[16]=0; return 0;
}
