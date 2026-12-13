#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#define HONDA_HOST_TEST
#define vTaskDelay(x) ((void)0)
static int init_count;
static const uint8_t *rx;
static int remaining;
static bool transmit(const uint8_t *data, int n)
{
    if (n == 11) init_count++;
    else assert(n == 5 && !memcmp(data,"\x20\x05\x00\x02\xd9",5));
    return true;
}
static bool receive(uint8_t *b)
{
    if (!remaining) return false;
    remaining--;
    *b = *rx++;
    return true;
}
#include "../main/honda.c"

int main(void)
{
    int fd[2];
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,fd));
    honda_session_t s = {0};
#define FEED(str) assert(honda_feed(&s, fd[0], (const uint8_t *)(str), sizeof(str)-1))
#define EXPECT(str) do { char buf[128]; int n = recv(fd[1],buf,sizeof buf,MSG_DONTWAIT); \
    assert(n == sizeof(str)-1 && !memcmp(buf,str,n)); } while (0)
    FEED("atz\r\nats0\rATL0\r01 0");
    EXPECT("HOBD v1.0\r\n>OK\r\n>OK\r>");
    rx = (const uint8_t *)"\x20\x05\x00\x02\xd9\x00\x05\x1f\x40\x9c";
    remaining = 10;
    FEED("c1\r");
    EXPECT("410C1F40\r>");
    rx -= 5;
    remaining = 5;
    FEED("\r");
    EXPECT("410C1F40\r>");
    assert(init_count == 1);
    rx = (const uint8_t *)"\x00\x05\x1f\x40\x00";
    remaining = 5;
    FEED("010C\r010C\r04\r");
    EXPECT("NO DATA\r>NO DATA\r>NO DATA\r>");
    assert(init_count == 2 && !s.ready);
    FEED("0100\r");
    EXPECT("4100BE3EB011\r>");
    close(fd[0]);
    close(fd[1]);
}
