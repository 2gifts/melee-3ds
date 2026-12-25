/* Messages of Slippi's matchmaking service (3.7.0: JSON text over a
 * WebSocket). No I/O here; tests/slippi_mm_tests.c. */
#ifndef SLIPPI_MM_MSG_H
#define SLIPPI_MM_MSG_H
#include <stddef.h>
#include <stdint.h>
#include "slippi_json.h"
#include "slippi_stun.h"

typedef struct {
    int secure;                 /* wss:// */
    char host[128], path[64];
    int port;
} slippi_mm_url;

typedef struct {
    const char *uid, *play_key, *connect_code, *display_name;
    const uint8_t *search_code; /* Shift-JIS bytes */
    int search_code_len;
    const char *app_version;
    const char *lan_ip;         /* "" when unknown */
    uint16_t local_port;
    const slippi_stun_result *stun;
} slippi_mm_join_info;

typedef enum { SLIPPI_MM_OTHER, SLIPPI_MM_JOINED, SLIPPI_MM_STATUS, SLIPPI_MM_MATCH, SLIPPI_MM_ERROR } slippi_mm_kind;

int slippi_mm_parse_url(const char *text, slippi_mm_url *out);   /* 0, or -1 */
/* Is it Project Slippi's own service (or any host of theirs)? */
int slippi_mm_is_real(const char *url);
void slippi_mm_build_join(sj_buf *b, const slippi_mm_join_info *j);
void slippi_mm_build_resume(sj_buf *b, const char *ticket_id, const char *token);
slippi_mm_kind slippi_mm_message_kind(const sj_node *msg);
#endif
