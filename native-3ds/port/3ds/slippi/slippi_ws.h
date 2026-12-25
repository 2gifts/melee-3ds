/* WebSocket client (RFC 6455) over any byte stream; text messages only. */
#ifndef SLIPPI_WS_H
#define SLIPPI_WS_H
#include <stddef.h>
#include <stdint.h>

/* The stream below: bytes read (0 = timeout) / 0 written, or < 0 when closed. */
typedef struct {
    void *ctx;
    int (*read)(void *ctx, uint8_t *buf, size_t size, int timeout_ms);
    int (*write)(void *ctx, const uint8_t *data, size_t len);
    void (*random)(void *buf, size_t len);
    uint64_t (*now_us)(void);
} slippi_ws_io;

#define SLIPPI_WS_MESSAGE_MAX 16384
#define SLIPPI_WS_CLOSED (-1)
#define SLIPPI_WS_BAD (-2)      /* not a WebSocket, or a message over the limit */

typedef struct {
    slippi_ws_io io;
    uint8_t rx[SLIPPI_WS_MESSAGE_MAX + 16];
    size_t have;
    size_t message;             /* bytes of a fragmented message so far */
    int in_message;
    int http_status;
} slippi_ws;

/* The upgrade; 0, or < 0 (see http_status). */
int slippi_ws_open(slippi_ws *ws, const slippi_ws_io *io, const char *host_header, const char *path, int timeout_ms);
int slippi_ws_send(slippi_ws *ws, const char *text, size_t len);
/* One text message, NUL-terminated: its length, 0 on timeout, or < 0. */
int slippi_ws_read(slippi_ws *ws, char *out, size_t size, int timeout_ms);
void slippi_ws_close(slippi_ws *ws);

/* Sec-WebSocket-Accept for a key. */
void slippi_ws_accept(const char *key, char out[29]);
#endif
