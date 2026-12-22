/* STUN binding messages (RFC 5389): the address and port the internet sees
 * for our netplay socket. No I/O here; tests/slippi_mm_tests.c. */
#ifndef SLIPPI_STUN_H
#define SLIPPI_STUN_H
#include <stddef.h>
#include <stdint.h>

#define SLIPPI_STUN_REQUEST_SIZE 20

typedef struct {
    int answers;                /* servers that answered, up to 2 */
    uint8_t ip[2][4];           /* the address each one saw */
    uint16_t port[2];
} slippi_stun_result;

void slippi_stun_request(uint8_t out[SLIPPI_STUN_REQUEST_SIZE], const uint8_t id[12]);
/* Is this datagram STUN at all (never an ENet packet)? */
int slippi_stun_is(const uint8_t *data, size_t len);
/* 0 and the mapped address when it answers the request `id`, else -1. */
int slippi_stun_response(const uint8_t id[12], const uint8_t *data, size_t len, uint8_t ip[4], uint16_t *port);
/* "cone", "symmetric" or "unknown", as Slippi's client names them. */
const char *slippi_stun_nat_type(const slippi_stun_result *r);
#endif
