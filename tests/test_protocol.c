#include "../main/uvk6_protocol.h"
#include <assert.h>
#include <string.h>
int main(void) {
    uint8_t request[16], reply[48]={0xab,0xcd,40,0,0x15,0x05,36,0};
    char version[17];
    assert(uvk6_crc((const uint8_t*)"123456789",9)==0x31c3);
    uvk6_version_request(request,0x12345678);
    assert(request[8]==0x78 && request[11]==0x12);
    assert(request[12]==(uint8_t)uvk6_crc(request+4,8));
    assert(request[13]==(uvk6_crc(request+4,8)>>8));
    memcpy(reply+8,"egzumer",7);
    reply[44]=reply[45]=0xff; reply[46]=0xdc; reply[47]=0xba;
    assert(uvk6_version_reply(reply,sizeof(reply),version)==0);
    assert(strcmp(version,"egzumer")==0);
    assert(uvk6_version_reply(reply,47,version)==-1);
    reply[47]=0;
    assert(uvk6_version_reply(reply,48,version)==-1);
    return 0;
}
