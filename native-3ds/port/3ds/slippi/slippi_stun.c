/* STUN binding messages (see slippi_stun.h). */
#include "slippi_stun.h"
#include <string.h>

static const uint8_t cookie[4] = {0x21, 0x12, 0xA4, 0x42};

static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

void slippi_stun_request(uint8_t out[SLIPPI_STUN_REQUEST_SIZE], const uint8_t id[12])
{
    memset(out, 0, SLIPPI_STUN_REQUEST_SIZE);
    out[1] = 0x01;                      /* binding request, no attributes */
    memcpy(out + 4, cookie, 4);
    memcpy(out + 8, id, 12);
}

int slippi_stun_is(const uint8_t *data, size_t len)
{
    return len >= 20 && (data[0] & 0xC0) == 0 && !memcmp(data + 4, cookie, 4) && 20 + be16(data + 2) == len;
}

int slippi_stun_response(const uint8_t id[12], const uint8_t *data, size_t len, uint8_t ip[4], uint16_t *port)
{
    int found = 0;
    if (!slippi_stun_is(data, len) || be16(data) != 0x0101 || memcmp(data + 8, id, 12) != 0) return -1;
    for (size_t at = 20; at + 4 <= len;) {
        unsigned type = be16(data + at), size = be16(data + at + 2);
        const uint8_t *v = data + at + 4;
        if (at + 4 + size > len) break;
        int xored = type == 0x0020;     /* XOR-MAPPED-ADDRESS wins over MAPPED-ADDRESS */
        if ((xored || (type == 0x0001 && !found)) && size >= 8 && v[1] == 0x01) {
            for (int i = 0; i < 4; ++i) ip[i] = (uint8_t)(v[4 + i] ^ (xored ? cookie[i] : 0));
            *port = (uint16_t)(be16(v + 2) ^ (xored ? be16(cookie) : 0));
            found = 1;
            if (xored) break;
        }
        at += 4 + ((size + 3) & ~3u);
    }
    return found && *port ? 0 : -1;
}

const char *slippi_stun_nat_type(const slippi_stun_result *r)
{
    if (r->answers < 2) return "unknown";
    return !memcmp(r->ip[0], r->ip[1], 4) && r->port[0] == r->port[1] ? "cone" : "symmetric";
}
