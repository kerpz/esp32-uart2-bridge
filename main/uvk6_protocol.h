#ifndef UVK6_PROTOCOL_H
#define UVK6_PROTOCOL_H
#include <stdint.h>
#include <stddef.h>
uint16_t uvk6_crc(const uint8_t *data, size_t length);
void uvk6_version_request(uint8_t frame[16], uint32_t session);
int uvk6_version_reply(const uint8_t *frame, size_t length, char version[17]);
#endif
